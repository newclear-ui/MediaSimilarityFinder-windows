#include <cmath>
#include "media_search_engine.h"
#include "backend_log.h"
#include "dataset_fingerprint.h"
#include "image_verify.h"
#include "semver.h"
#include "path_utils.h"
#include "incremental_scanner.h"
#include "media_pipeline.h"
#include "video_fingerprint.h"
#include "monitor.h"
#include "stall_watchdog.h"
#include "walker_queue.h"
#include "similarity.h"
#include <filesystem>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <cstdlib>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <future>
namespace msf {
static MediaKind kindOf(const std::string&p){return Scanner::isVideoPath(path_from_utf8(p))?MediaKind::Video:MediaKind::Image;}
static std::uint64_t foldVideoHashes(const std::vector<std::uint64_t>& values){
  std::uint64_t h=0x9e3779b97f4a7c15ULL;
  for(const auto v:values){ h^=v+0x9e3779b97f4a7c15ULL+(h<<6)+(h>>2); h=(h<<13)|(h>>51); }
  return h ? h : 1;
}
// 0.9.4.197: persisted forced-partial video paths (newline-separated in meta).
static constexpr const char* kForcedPartialMetaKey = "video_forced_partial_paths";
static std::set<std::string> parsePathLines(const std::string& s){
  std::set<std::string> out; std::string line;
  for(char ch:s){
    if(ch=='\n'||ch=='\r'){ if(!line.empty()){ out.insert(line); line.clear(); } }
    else line.push_back(ch);
  }
  if(!line.empty()) out.insert(line);
  return out;
}
static std::string joinPathLines(const std::set<std::string>& s){
  std::string out;
  for(const auto& p:s){ if(!out.empty()) out.push_back('\n'); out+=p; }
  return out;
}
static bool stopped(ScanControl* c){ if(!c) return false; while(c->pause.load()&&!c->cancel.load())std::this_thread::sleep_for(std::chrono::milliseconds(80)); return c->cancel.load(); }
struct AnalysisJob {
  FileState state; bool ok=false; bool changed=false;
  // 0.9.4.180 (P2 profiling): worker-side measurements carried to the main
  // thread so telemetry/DB settlement remain single-threaded.
  std::size_t index=0, keptFrames=0;
  double buildMs=0;
  VideoBuildStats videoStats;
};
struct ActiveVideoJob { std::size_t index=0; std::future<AnalysisJob> fut; };
struct VideoGroupStat { std::size_t submitted=0, done=0; double maxBuildMs=0; bool prepared=false; };
// Terminal scan outcome, passed explicitly to finishScan. Never inferred from
// the live cancel flag: a DB failure followed by a later Stop must still
// report Failed (failed=true, cancelled=false), not Cancelled.
enum class ScanTerminal { Completed, Cancelled, Failed };
bool MediaSearchEngine::openIndex(const std::string& p){ managedIndexActive_=false; if(!db_.open(p)||!db_.initialize()) return false; candidateStates_=db_.all(); rebuildCandidateIndexes(); return videoEngine_.openPersistentCache(p+".video_cache.sqlite"); }
void MediaSearchEngine::close(){ videoEngine_.closePersistentCache(); db_.close(); managedIndexActive_=false; }
bool MediaSearchEngine::openIndexForRoot(const std::string& rootPath, const std::string& applicationDirectory){
 IndexPaths paths; if(!IndexManager::resolve(path_from_utf8(applicationDirectory),path_from_utf8(rootPath),paths)) return false;
 if(!db_.open(path_to_utf8(paths.database))||!db_.initialize()) return false;
 if(!videoEngine_.openPersistentCache(path_to_utf8(paths.videoCache))) return false;
 managedIndex_=paths; managedIndexActive_=true; candidateStates_=db_.all(); rebuildCandidateIndexes(); return true;
}
bool MediaSearchEngine::saveMatches(const std::vector<SearchMatch>& matches){
  std::vector<StoredMatch> s; s.reserve(matches.size());
  for(const auto& m:matches) s.push_back({m.leftPath,m.rightPath,m.percent});
  return db_.saveMatches(s);
}
static void loadVideoAnchors(const VideoFingerprintEngine& engine, MediaFile& mf);
std::vector<SearchMatch> MediaSearchEngine::loadMatches() const{
  std::vector<SearchMatch> out; const auto s=db_.loadMatches(); out.reserve(s.size());
  // 0.9.4.106/0.9.4.113: content-identity flag for the display badge.
  // candidateStates_ is the DB snapshot taken at open — the same generation
  // the quick-load reads — so the join costs no extra table scan. The quick
  // hash is only the candidate gate; the badge requires full-content hash
  // equality (audit B1), memoized per path so one load reads each candidate
  // file at most once.
  std::vector<FileState> local;
  const std::vector<FileState>* sp=&candidateStates_;
  if(candidateStates_.empty()){ local=db_.all(); sp=&local; }
  std::unordered_map<std::string,std::pair<std::uint64_t,const std::string*>> id;
  id.reserve(sp->size()*2+1);
  for(const auto& x:*sp) id.emplace(x.path,std::make_pair(x.size,&x.quickHash));
  std::unordered_map<std::string,std::string> fullMemo;
  // 0.9.4.114 hotfix: return BY VALUE. The 0.9.4.113 version returned a
  // reference into the map and the second lookup's insert/rehash invalidated
  // the first reference — a use-after-free that crashed the backend on real
  // datasets (field: crash exit code 62097 on Load and on Start Scan, both of
  // which run this quick-load path). Small test sets never rehashed, so CI
  // missed it; the big-pairs case in search_engine_test now forces rehashes.
  const auto fullHex=[&](const std::string& p)->std::string{
    const auto it=fullMemo.find(p);
    if(it!=fullMemo.end()) return it->second;
    std::string hex; sha256FileHex(p,hex);
    fullMemo.emplace(p,hex);
    return hex;
  };
  for(const auto& m:s){
    SearchMatch sm{m.left,m.right,m.percent};
    const auto a=id.find(m.left), b=id.find(m.right);
    if(a!=id.end()&&b!=id.end()&&a->second.first==b->second.first&&
       a->second.first<=kContentConfirmMaxBytes&&
       !a->second.second->empty()&&*a->second.second==*b->second.second){
      const std::string ha=fullHex(m.left); const std::string hb=fullHex(m.right);
      if(!ha.empty()&&ha==hb) sm.contentIdentical=true;
    }
    out.push_back(std::move(sm));
  }
  return out;
}
std::size_t MediaSearchEngine::cleanupMissingOnDisk(const std::string& root){
  // 0.9.4.116: stale members from external deletes. The old rescan left the
  // match pairs of deleted files behind (remove() touched the files row only),
  // so Load / quick-load kept listing phantom group members (0-byte size,
  // blank detail). Validate the stored match endpoints against the filesystem
  // and forget the missing ones before the list is built. The root check
  // makes an unreachable root a no-op: an offline drive must never wipe the
  // index (and a rescan of an empty root would have the same authority, so
  // the semantics stay consistent with the scan).
  std::error_code ec;
  if(root.empty()||!std::filesystem::is_directory(path_from_utf8(root),ec)||ec) return 0;
  const auto stored=db_.loadMatches();
  if(stored.empty()) return 0;
  std::unordered_set<std::string> paths; paths.reserve(stored.size()*2+1);
  for(const auto& m:stored){ paths.insert(m.left); paths.insert(m.right); }
  std::vector<std::string> missing;
  for(const auto& p:paths){
    std::error_code e2;
    if(!std::filesystem::exists(path_from_utf8(p),e2)&&!e2) missing.push_back(p);
  }
  if(missing.empty()) return 0;
  if(!db_.forget(missing)) return 0;
  msf::backendLogLine(std::string("diskCleanup missing=")+std::to_string(missing.size()));
  return missing.size();
}
bool MediaSearchEngine::revalidateMatches(ScanControl* control, int* kept, int* dropped){
  if(kept) *kept=0; if(dropped) *dropped=0;
  if(!semverLess(db_.engineVersion(), kEngineVersion)) return true; // current: nothing to do
  const auto stored=db_.loadMatches();
  if(stored.empty()){ db_.setEngineVersion(kEngineVersion); return true; }
  const auto states=db_.all();
  std::unordered_map<std::string,const FileState*> byPath; byPath.reserve(states.size()*2+1);
  for(const auto& x:states) byPath.emplace(x.path,&x);
  // Disk freshness in the scanner's own unit (milliseconds ??raw counts differ
  // by clock granularity). Missing or changed files cannot safely retain an old
  // verdict; the next scan will recreate a current pair if it still matches.
  auto fresh=[&](const FileState& x)->bool{
    std::error_code ec; const auto fp=path_from_utf8(x.path);
    const auto sz=std::filesystem::file_size(fp,ec); if(ec) return true;
    const auto mt=std::chrono::duration_cast<std::chrono::milliseconds>(
      std::filesystem::last_write_time(fp,ec).time_since_epoch()).count(); if(ec) return true;
    return (std::uint64_t)sz==x.size && (std::int64_t)mt==x.modified;
  };
  auto toMedia=[&](const FileState& x)->MediaFile{
    MediaFile mf{x.path,(MediaKind)x.kind,x.size,(std::uint64_t)x.modified,x.fingerprint,x.mirrorFingerprint,x.crop4x3,x.crop1x1,x.crop9x16,x.mirrorCrop4x3,x.mirrorCrop1x1,x.mirrorCrop9x16,x.duration};
    mf.quickHash=x.quickHash; // 0.9.4.106: content-identity badge input
    if((MediaKind)x.kind==MediaKind::Video) loadVideoAnchors(videoEngine_,mf);
    return mf;
  };
  // One shared cache-backed temporal engine for the whole pass: video pairs
  // whose fingerprints are cached skip re-decode entirely (same verdicts).
  std::vector<StoredMatch> survivors; survivors.reserve(stored.size());
  std::size_t n=0;
  for(const auto& m:stored){
    if(control && ((++n & 31)==0) && control->cancel.load()) return false;
    // 0.9.4.85: report revalidation progress so the UI is not frozen at 0 while
    // every stored pair is re-verified (image decodes). Throttling is the
    // caller's job; this fires per pair.
    if(control && control->revalidateProgress && ((n & 15)==0))
      control->revalidateProgress(n, stored.size());
    auto it1=byPath.find(m.left), it2=byPath.find(m.right);
    if(it1==byPath.end()||it2==byPath.end()){ if(dropped)++*dropped; continue; }
    const FileState &a=*it1->second, &b=*it2->second;
    if(!fresh(a)||!fresh(b)){ if(dropped)++*dropped; continue; }
    if(!a.fingerprint||!b.fingerprint){ if(dropped)++*dropped; continue; }
    // Exact pipeline verdict on the two files (L1 + anchors + temporal + SSIM
    // gates, same code as scans). Pair-bounded and one-time per engine bump.
    ScanPipeline pipe; pipe.setSharedTemporalEngine(&videoEngine_); pipe.setVideoGpuBackend(&videoGpu_); pipe.setVideoGpuActivity(&gpuActive_);
    pipe.add(toMedia(a)); pipe.add(toMedia(b));
    auto st=pipe.analyze(8);
    if(!st.matches.empty()){ survivors.push_back({m.left,m.right,st.matches.front().percent}); if(kept)++*kept; }
    else if(dropped) ++*dropped;
  }
  if(control && control->revalidateProgress) control->revalidateProgress(stored.size(), stored.size());
  if(!db_.saveMatches(survivors)) return false;
  db_.setEngineVersion(kEngineVersion);
  return true;
}
bool MediaSearchEngine::reverifyStoredDuplicates(ScanControl* control, ReverifyStats* stats){
  ReverifyStats st{};
  const auto stored=db_.loadMatches();
  st.pairsBefore=stored.size();
  if(stored.empty()){ if(stats)*stats=st; return true; }
  std::vector<std::string> members; members.reserve(stored.size()*2);
  {
    std::unordered_set<std::string> seen; seen.reserve(stored.size()*2+1);
    for(const auto& m:stored){
      if(seen.insert(m.left).second) members.push_back(m.left);
      if(seen.insert(m.right).second) members.push_back(m.right);
    }
  }
  st.members=members.size();
  const auto states=db_.all();
  std::unordered_map<std::string,FileState> byPath; byPath.reserve(states.size()*2+1);
  for(const auto& x:states) byPath.emplace(x.path,x);
  // 1) verify phase: stat + 64 KiB quick hash of every member (no walk, no
  //    analysis). A stat mismatch is already "changed"; the hash read is what
  //    catches size+mtime-preserving edits.
  std::unordered_map<std::string,FileState> freshRows;
  std::unordered_set<std::string> changedPaths;
  std::size_t i=0;
  for(const auto& p:members){
    if(control && ((++i & 31)==0) && control->cancel.load()) return false;
    if(control && control->revalidateProgress && ((i & 31)==0))
      control->revalidateProgress(i, members.size());
    const auto it=byPath.find(p);
    if(it==byPath.end()) continue;
    const fs::path fp=path_from_utf8(p);
    std::error_code ec;
    const auto sz=std::filesystem::file_size(fp,ec);
    if(ec) continue; // vanished after cleanupMissingOnDisk: next scan reconciles
    const auto mt=std::chrono::duration_cast<std::chrono::milliseconds>(
      std::filesystem::last_write_time(fp,ec).time_since_epoch()).count();
    if(ec) continue;
    const FileState& row=it->second;
    bool ch=false;
    std::string qh;
    if((std::uint64_t)sz!=row.size || (std::int64_t)mt!=(std::int64_t)row.modified){
      ch=true;
    } else {
      qh=Scanner::quickHash64k(fp);
      if(qh.empty() || qh!=row.quickHash) ch=true;
    }
    ++st.checked;
    if(ch){
      changedPaths.insert(p);
      FileState nf=row;
      nf.size=(std::uint64_t)sz; nf.modified=(std::int64_t)mt;
      nf.quickHash=qh.empty()?Scanner::quickHash64k(fp):qh;
      freshRows.emplace(p,std::move(nf));
    }
  }
  if(control && control->revalidateProgress) control->revalidateProgress(members.size(), members.size());
  st.changed=changedPaths.size();
  st.pairsAfter=st.pairsBefore;
  if(changedPaths.empty()){ if(stats)*stats=st; return true; }
  if(control && control->cancel.load()) return false;
  // 2) re-analysis + targeted re-verification + persistence in ONE transaction:
  //    a cancel or failure rolls rows and pairs back together (no partial set).
  if(!db_.beginTransaction()) return false;
  bool ok=true;
  {
    std::vector<std::string> imgPaths;
    imgPaths.reserve(changedPaths.size());
    for(const auto& p:changedPaths) if(kindOf(p)==MediaKind::Image) imgPaths.push_back(p);
    if(!imgPaths.empty()){
      MediaPipeline pipeline;
      const std::size_t gpuBatch=std::max<std::size_t>(1,recommended_gpu_batch_size(policy_,256));
      auto results=pipeline.imageBatch(imgPaths, policy_.gpuEnabled, gpuBatch, &gpuActive_, nullptr);
      for(auto& ir:results){
        if(control && control->cancel.load()){ ok=false; break; }
        const auto fit=freshRows.find(ir.path); if(fit==freshRows.end()) continue;
        FileState x=fit->second; x.kind=(int)MediaKind::Image;
        if(ir.ok){
          x.fingerprint=ir.fingerprint; x.mirrorFingerprint=ir.mirrorFingerprint;
          x.crop4x3=ir.crops.a4x3; x.crop1x1=ir.crops.a1x1; x.crop9x16=ir.crops.a9x16;
          x.mirrorCrop4x3=ir.crops.mirrorA4x3; x.mirrorCrop1x1=ir.crops.mirrorA1x1; x.mirrorCrop9x16=ir.crops.mirrorA9x16;
          x.analysisFailed=false;
          if(ir.hasColorThumb)
            putColorThumb(ir.path, ir.colorThumb.width, ir.colorThumb.height, std::move(ir.colorThumb.bgra));
        } else {
          x.fingerprint=0; x.analysisFailed=true;
          x.mirrorFingerprint=0; x.crop4x3=x.crop1x1=x.crop9x16=0; x.mirrorCrop4x3=x.mirrorCrop1x1=x.mirrorCrop9x16=0;
        }
        if(!db_.upsert(x)){ ok=false; break; }
        ++st.reanalyzed;
      }
    }
  }
  if(ok){
    for(const auto& p:changedPaths){
      if(control && control->cancel.load()){ ok=false; break; }
      if(kindOf(p)!=MediaKind::Video) continue;
      const auto fit=freshRows.find(p); if(fit==freshRows.end()) continue;
      FileState x=fit->second; x.kind=(int)MediaKind::Video;
      VideoFingerprint vf; VideoBuildStats vstats;
      const std::atomic<bool>* cancelPtr = control ? &control->cancel : nullptr;
      if(videoEngine_.build(x.path,vf,policy_.gpuEnabled?&videoGpu_:nullptr,&gpuActive_,&vstats,cancelPtr)
         && !vf.hashes.empty()){
        x.duration=vf.duration;
        x.fingerprint=foldVideoHashes(vf.hashes); x.mirrorFingerprint=foldVideoHashes(vf.mirrorHashes);
        x.crop4x3=vf.crop4x3; x.crop1x1=vf.crop1x1; x.crop9x16=vf.crop9x16;
        x.mirrorCrop4x3=vf.mirrorCrop4x3; x.mirrorCrop1x1=vf.mirrorCrop1x1; x.mirrorCrop9x16=vf.mirrorCrop9x16;
        x.analysisFailed=false;
      } else {
        x.fingerprint=0; x.analysisFailed=true;
        x.mirrorFingerprint=0; x.crop4x3=x.crop1x1=x.crop9x16=0; x.mirrorCrop4x3=x.mirrorCrop1x1=x.mirrorCrop9x16=0;
      }
      if(!db_.upsert(x)){ ok=false; break; }
      ++st.reanalyzed;
    }
  }
  std::vector<StoredMatch> survivors;
  if(ok){
    const auto nowStates=db_.all();
    files_.clear(); files_.reserve(nowStates.size());
    for(const auto& x:nowStates){
      files_.push_back({x.path,(MediaKind)x.kind,x.size,(std::uint64_t)x.modified,x.fingerprint,x.mirrorFingerprint,x.crop4x3,x.crop1x1,x.crop9x16,x.mirrorCrop4x3,x.mirrorCrop1x1,x.mirrorCrop9x16,x.duration});
      files_.back().quickHash=x.quickHash;
    }
    std::vector<char> changedFlags(files_.size(),0);
    for(std::size_t k=0;k<files_.size();++k)
      if(changedPaths.find(files_[k].path)!=changedPaths.end()) changedFlags[k]=1;
    ScanPipeline pipe; pipe.setSharedTemporalEngine(&videoEngine_);
    pipe.setVideoGpuBackend(&videoGpu_); pipe.setVideoGpuActivity(&gpuActive_);
    for(const auto& f:files_) pipe.add(f);
    const auto stopCheck=[&]()->bool{ return control && control->cancel.load(); };
    std::vector<StoredMatch> emitted;
    pipe.analyze(8,[&](const MediaMatch& m){
      const auto& lf=pipe.files();
      if(m.left<lf.size() && m.right<lf.size())
        emitted.push_back({lf[m.left].path, lf[m.right].path, m.percent});
    }, stopCheck, &changedFlags, /*skipBothChangedImages=*/false);
    if(control && control->cancel.load()) ok=false;
    if(ok){
      // Untouched stored pairs keep their verdict; pairs touching a changed
      // file are replaced by this pass (dropped when no longer valid, newly
      // discovered matches included).
      survivors.reserve(stored.size()+emitted.size());
      for(const auto& m:stored)
        if(changedPaths.find(m.left)==changedPaths.end() &&
           changedPaths.find(m.right)==changedPaths.end()) survivors.push_back(m);
      for(auto& m:emitted) survivors.push_back(std::move(m));
      if(!db_.saveMatchesNoTransaction(survivors)) ok=false;
    }
  }
  if(!ok){ db_.rollbackTransaction(); return false; }
  if(!db_.commitTransaction()){ db_.rollbackTransaction(); return false; }
  // Refresh the cached DB view: loadMatches' identity badge joins against it,
  // so the updated rows/hashes must be visible immediately.
  candidateStates_=db_.all();
  rebuildCandidateIndexes();
  st.pairsAfter=survivors.size();
  if(stats)*stats=st;
  return true;
}

bool MediaSearchEngine::upsertFingerprint(const std::string& path, std::uint64_t fingerprint, int kind, std::uint64_t size, std::int64_t modified, std::uint64_t mirrorFingerprint, std::uint64_t crop4x3, std::uint64_t crop1x1, std::uint64_t crop9x16, std::uint64_t mirrorCrop4x3, std::uint64_t mirrorCrop1x1, std::uint64_t mirrorCrop9x16) {
 FileState x; x.path=path; x.fingerprint=fingerprint; x.mirrorFingerprint=mirrorFingerprint; x.crop4x3=crop4x3; x.crop1x1=crop1x1; x.crop9x16=crop9x16; x.mirrorCrop4x3=mirrorCrop4x3; x.mirrorCrop1x1=mirrorCrop1x1; x.mirrorCrop9x16=mirrorCrop9x16; x.kind=kind; x.size=size; x.modified=modified; if(!db_.upsert(x)) return false; candidateStates_=db_.all(); rebuildCandidateIndexes(); return true;
}
void MediaSearchEngine::rebuildCandidateIndexes(){
 imageCandidates_.clear(); videoCandidates_.clear(); videoCrop4x3_.clear(); videoCrop1x1_.clear(); videoCrop9x16_.clear(); imageCrop4x3_.clear(); imageCrop1x1_.clear(); imageCrop9x16_.clear();
 imageCandidates_.reserve(candidateStates_.size()); videoCandidates_.reserve(candidateStates_.size()); videoCrop4x3_.reserve(candidateStates_.size()); videoCrop1x1_.reserve(candidateStates_.size()); videoCrop9x16_.reserve(candidateStates_.size()); imageCrop4x3_.reserve(candidateStates_.size()); imageCrop1x1_.reserve(candidateStates_.size()); imageCrop9x16_.reserve(candidateStates_.size());
 for(std::size_t i=0;i<candidateStates_.size();++i){ const auto& x=candidateStates_[i]; if(!x.fingerprint) continue; if(x.kind==(int)MediaKind::Image){ imageCandidates_.add(i,x.fingerprint); if(x.mirrorFingerprint) imageCandidates_.add(i,x.mirrorFingerprint); if(x.crop4x3) imageCrop4x3_.add(i,x.crop4x3); if(x.crop1x1) imageCrop1x1_.add(i,x.crop1x1); if(x.crop9x16) imageCrop9x16_.add(i,x.crop9x16); } else if(x.kind==(int)MediaKind::Video){ videoCandidates_.add(i,x.fingerprint); if(x.mirrorFingerprint) videoCandidates_.add(i,x.mirrorFingerprint); if(x.crop4x3) videoCrop4x3_.add(i,x.crop4x3); if(x.crop1x1) videoCrop1x1_.add(i,x.crop1x1); if(x.crop9x16) videoCrop9x16_.add(i,x.crop9x16); } }
}
bool MediaSearchEngine::removePath(const std::string& path) {
  // 0.9.4.116: also drop the match pairs and thumbnails. The old files-row-only
  // removal left a phantom group member when the realtime monitor observed a
  // deletion (same defect the scan reconciliation had).
  if(!db_.forget(std::vector<std::string>{path})) return false;
  candidateStates_=db_.all(); rebuildCandidateIndexes(); return true;
}
std::vector<SearchMatch> MediaSearchEngine::compareFingerprint(std::uint64_t fingerprint, int kind, double thresholdPercent, const std::string& excludePath, std::uint64_t mirrorFingerprint, std::uint64_t crop4x3, std::uint64_t crop1x1, std::uint64_t crop9x16, std::uint64_t mirrorCrop4x3, std::uint64_t mirrorCrop1x1, std::uint64_t mirrorCrop9x16) const {
 std::vector<SearchMatch> out; const double threshold=std::clamp(thresholdPercent,0.0,100.0); const unsigned maxDistance=static_cast<unsigned>(std::floor(64.0*(100.0-threshold)/100.0));
 const CandidateIndex* index=(kind==(int)MediaKind::Image)?&imageCandidates_:&videoCandidates_; std::vector<Candidate> candidates=index->query(fingerprint,maxDistance);
 if(mirrorFingerprint){auto a=index->query(mirrorFingerprint,maxDistance);candidates.insert(candidates.end(),a.begin(),a.end());}
 if(kind==(int)MediaKind::Image){
   const std::pair<std::uint64_t,const CandidateIndex*> crops[]={{crop4x3,&imageCrop4x3_},{crop1x1,&imageCrop1x1_},{crop9x16,&imageCrop9x16_}};
   for(auto [h,ci]:crops) if(h){auto a=ci->query(h,maxDistance);candidates.insert(candidates.end(),a.begin(),a.end());}
   const std::uint64_t mirrors[]={mirrorCrop4x3,mirrorCrop1x1,mirrorCrop9x16}; const CandidateIndex* cis[]={&imageCrop4x3_,&imageCrop1x1_,&imageCrop9x16_};
   for(int i=0;i<3;++i) if(mirrors[i]){auto a=cis[i]->query(mirrors[i],maxDistance);candidates.insert(candidates.end(),a.begin(),a.end());}
 }
 if(kind==(int)MediaKind::Video){
   const std::pair<std::uint64_t,const CandidateIndex*> crops[]={{crop4x3,&videoCrop4x3_},{crop1x1,&videoCrop1x1_},{crop9x16,&videoCrop9x16_}};
   for(auto [h,ci]:crops) if(h){auto a=ci->query(h,maxDistance);candidates.insert(candidates.end(),a.begin(),a.end());}
   const std::uint64_t mirrors[]={mirrorCrop4x3,mirrorCrop1x1,mirrorCrop9x16}; const CandidateIndex* cis[]={&videoCrop4x3_,&videoCrop1x1_,&videoCrop9x16_};
   for(int i=0;i<3;++i) if(mirrors[i]){auto a=cis[i]->query(mirrors[i],maxDistance);candidates.insert(candidates.end(),a.begin(),a.end());}
 }
 std::sort(candidates.begin(),candidates.end(),[](const Candidate&a,const Candidate&b){return a.index==b.index?a.distance<b.distance:a.index<b.index;}); candidates.erase(std::unique(candidates.begin(),candidates.end(),[](const Candidate&a,const Candidate&b){return a.index==b.index;}),candidates.end());
  auto loadTemporal=[&](const std::string& path, VideoFingerprint& vf, VideoCropFingerprint& cf)->bool{
    return videoEngine_.buildFull(path, vf, cf, 96);
  };
  auto bestFullAgainst=[&](const FileState& x){
   double z=0; const std::uint64_t qFull[]={fingerprint,mirrorFingerprint}; const std::uint64_t tFull[]={x.fingerprint,x.mirrorFingerprint};
   for(auto a:qFull)if(hash_usable(a))for(auto b:tFull)if(hash_usable(b))z=std::max(z,hash_similarity(a,b));
   return z;
  };
  auto bestAgainst=[&](const FileState& x){
   double best=bestFullAgainst(x);
   const std::uint64_t qFull[]={fingerprint,mirrorFingerprint}; const std::uint64_t tFull[]={x.fingerprint,x.mirrorFingerprint};
   if(kind==(int)MediaKind::Image){
     const std::uint64_t qc[]={crop4x3,crop1x1,crop9x16,mirrorCrop4x3,mirrorCrop1x1,mirrorCrop9x16};
     const std::uint64_t tc[]={x.crop4x3,x.crop1x1,x.crop9x16,x.mirrorCrop4x3,x.mirrorCrop1x1,x.mirrorCrop9x16};
     for(auto a:qc)if(hash_usable(a))for(auto b:tFull)if(hash_usable(b))best=std::max(best,hash_similarity(a,b));
     for(auto a:qFull)if(hash_usable(a))for(auto b:tc)if(hash_usable(b))best=std::max(best,hash_similarity(a,b));
     const std::uint64_t qSame[][2]={{crop4x3,mirrorCrop4x3},{crop1x1,mirrorCrop1x1},{crop9x16,mirrorCrop9x16}};
     const std::uint64_t tSame[][2]={{x.crop4x3,x.mirrorCrop4x3},{x.crop1x1,x.mirrorCrop1x1},{x.crop9x16,x.mirrorCrop9x16}};
     for(int r=0;r<3;++r) for(auto a:qSame[r]) if(hash_usable(a)) for(auto b:tSame[r]) if(hash_usable(b)) best=std::max(best,hash_similarity(a,b));
   } else if(kind==(int)MediaKind::Video){
     const double full = best;
     double cropBest = full;
     const std::uint64_t qCropPairs[][2]={{crop4x3,mirrorCrop4x3},{crop1x1,mirrorCrop1x1},{crop9x16,mirrorCrop9x16}};
     const std::uint64_t tCropPairs[][2]={{x.crop4x3,x.mirrorCrop4x3},{x.crop1x1,x.mirrorCrop1x1},{x.crop9x16,x.mirrorCrop9x16}};
     for(int r=0;r<3;++r) for(auto a:qCropPairs[r]) if(hash_usable(a)) for(auto b:tCropPairs[r]) if(hash_usable(b)) cropBest=std::max(cropBest,hash_similarity(a,b));
     for(int r=0;r<3;++r) for(auto a:qCropPairs[r]) if(hash_usable(a)) for(auto b:tFull) if(hash_usable(b)) cropBest=std::max(cropBest,hash_similarity(a,b));
     for(int r=0;r<3;++r) for(auto a:qFull) if(hash_usable(a)) for(auto b:tCropPairs[r]) if(hash_usable(b)) cropBest=std::max(cropBest,hash_similarity(a,b));
     // Crop-only video hits earn temporal confirmation instead of matching
     // outright (same rule as the batch analyze path): full-frame hits match
     // immediately, crop-only pairs must survive DTW+SSIM verification.
     // Empty excludePath (adhoc queries) keeps the legacy raw verdict.
     if(full >= threshold || excludePath.empty()){ best = std::max(full,cropBest); }
     else if(cropBest >= std::max(0.0,threshold-12.0) && (!expensiveStageGuard_ || expensiveStageGuard_())){
      VideoFingerprint qa,ta; VideoCropFingerprint qCrop,tCrop;
      best = full;
       if(loadTemporal(excludePath,qa,qCrop) && loadTemporal(x.path,ta,tCrop)){ VideoSimilarityOptions options{threshold,8,2}; options.gpu=&videoGpu_; options.gpuActivity=&gpuActive_; best=std::max(best,video_crop_similarity(qa,qCrop,ta,tCrop,options)); }
     } else best = cropBest;
   }
   return best;
 };
  for(const auto& c:candidates){if(c.index>=candidateStates_.size())continue;const auto&x=candidateStates_[c.index];if(x.path==excludePath||x.fingerprint==0||x.kind!=kind)continue;double pct=bestAgainst(x);if(pct>=threshold){
   // Same image second stage as the scan paths (monitor live matches share
   // the false-positive profile). Empty excludePath (adhoc queries) skips
   // verification and keeps the raw Hamming verdict.
   if(kind==(int)MediaKind::Image&&!excludePath.empty())
     pct=verifyImagePair(excludePath,x.path,true,pct,threshold);
   if(pct>=threshold)out.push_back({"",x.path,pct});}}
 std::sort(out.begin(),out.end(),[](const SearchMatch&a,const SearchMatch&b){return a.percent>b.percent;}); return out;
}
// L1 temporal anchors: per-frame hashes loaded read-only from the persistent
// video cache (never decoded here ??cache misses simply yield no anchors and
// the video falls back to XOR-only candidacy). Strided to at most 16 so very
// long videos cannot flood the candidate index.
static constexpr std::size_t kMaxAnchors = 16;
static void loadVideoAnchors(const VideoFingerprintEngine& engine, MediaFile& mf){
  VideoFingerprint vf;
  if(!engine.loadPersistent(mf.path, mf.size, mf.modified, vf, nullptr) || vf.hashes.empty()) return;
  const std::size_t n = vf.hashes.size();
  const std::size_t stride = (n + kMaxAnchors - 1) / kMaxAnchors;
  mf.anchors.reserve(std::min(n, kMaxAnchors));
  for(std::size_t i = 0; i < n && mf.anchors.size() < kMaxAnchors; i += stride)
    if(vf.hashes[i]) mf.anchors.push_back(vf.hashes[i]);
}
void MediaSearchEngine::beginTelemetry(const TelemetryConfig& cfg, bool withSampler) {
  telemetry_.start(cfg);
  if (withSampler) telemetry_.startSampler([this]() { return gpuActive_.load(std::memory_order_relaxed); });
}
void MediaSearchEngine::putColorThumb(const std::string& path, int w, int h, std::vector<unsigned char>&& bgra) const {
  if (w <= 0 || h <= 0 || bgra.size() != (std::size_t)w * h * 4) return;
  std::lock_guard<std::mutex> lock(thumbMutex_);
  auto it = thumbMap_.find(path);
  if (it != thumbMap_.end()) {
    it->second->second.w = w; it->second->second.h = h;
    it->second->second.bgra = std::move(bgra);
    thumbList_.splice(thumbList_.begin(), thumbList_, it->second);
    return;
  }
  while (thumbMap_.size() >= kColorThumbMax) {
    thumbMap_.erase(thumbList_.back().first);
    thumbList_.pop_back();
  }
  ColorThumb t; t.w = w; t.h = h; t.bgra = std::move(bgra);
  thumbList_.emplace_front(path, std::move(t));
  thumbMap_[path] = thumbList_.begin();
}
bool MediaSearchEngine::getColorThumb(const std::string& path, int& w, int& h, std::vector<unsigned char>& bgra) const {
  std::lock_guard<std::mutex> lock(thumbMutex_);
  auto it = thumbMap_.find(path);
  if (it == thumbMap_.end()) return false;
  thumbList_.splice(thumbList_.begin(), thumbList_, it->second);
  w = it->second->second.w; h = it->second->second.h; bgra = it->second->second.bgra;
  return w > 0 && h > 0 && bgra.size() == (std::size_t)w * h * 4;
}
bool MediaSearchEngine::getVideoThumb(const std::string& path, std::vector<unsigned char>& gray48) const {
  return videoEngine_.peekThumb48(path, gray48);
}
SearchReport MediaSearchEngine::scan(const std::string& root,unsigned maxDistance,ScanControl* control){ SearchReport r; files_.clear(); gpuImagesProcessed_.store(0); analyzedCount_.store(0); unchangedCount_.store(0); gpuActive_.store(false,std::memory_order_relaxed);
  // 0.9.4.170 (F-2): reset HW decode accounting with the other per-scan counters.
  hwFiles_.store(0); hwFallbacks_.store(0); { std::lock_guard<std::mutex> lk(hwMutex_); hwBackend_.clear(); hwCodecs_.clear(); } const bool tx= db_.beginTransaction(); if(!tx) return r;
  // 0.9.4.81: record the selected analyze mode once, up front, so a final
  // comparison test can attribute a run's log to a mode without parsing
  // anything else. Stable one-word keys: B (Sequential) / A (Live) / AB (Hybrid).
  const AnalyzeMode analyzeMode = control ? control->analyzeMode : AnalyzeMode::Sequential;
  msf::backendLogLine(std::string("scanAnalyzeMode=") + analyzeModeKey(analyzeMode));
  auto old=db_.all();
  std::unordered_map<std::string,FileState> oldByPath; oldByPath.reserve(old.size()*2+1); for(const auto&x:old) oldByPath.emplace(x.path,x);
  // 0.9.4.201: recovery mode is per-scan and affects only failed-file retries.
  const bool recoverBroken = control && control->recoverBroken;
  videoEngine_.setForceIncomplete(recoverBroken);
  // 0.9.4.197: forced partial-fingerprint paths persisted in index meta. Prune
  // entries whose file rows are gone, so the report never shows stale paths.
  std::set<std::string> forcedPartialVideos=parsePathLines(db_.metaValue(kForcedPartialMetaKey));
  for(auto it=forcedPartialVideos.begin(); it!=forcedPartialVideos.end();){
    if(oldByPath.find(*it)==oldByPath.end()) it=forcedPartialVideos.erase(it); else ++it;
  }
  auto persistForcedPartialVideos=[&](){
    db_.setMetaValue(kForcedPartialMetaKey, joinPathLines(forcedPartialVideos));
  };
  // 0.9.4.156 (V workstream): the generation stamp carries the sampling
  // policy. Any policy change regrids once (full video re-analysis) so a
  // fingerprint built under one policy is never reused by another.
  const std::string effectiveSamplingGeneration =
      std::string(kSamplingGeneration) + ":" + videoPolicy_.policyId();
  const bool videoRegrid=(db_.samplingGeneration()!=effectiveSamplingGeneration);
 const bool hasIgnored=control && !control->ignoredPaths.empty();
  const int workers=recommended_worker_count(policy_,static_cast<int>(std::thread::hardware_concurrency()));
  const std::size_t gpuBatch=std::max<std::size_t>(1,recommended_gpu_batch_size(policy_,256));
  const auto telemetryT0=std::chrono::steady_clock::now();
  auto telemetryMsSince=[&](){ return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-telemetryT0).count(); };
  MediaPipeline imagePipeline;
  TelemetryConfig bcfg; bcfg.root=root; bcfg.build=(control&&!control->buildVersion.empty()?control->buildVersion:"?"); bcfg.engine=kEngineVersion; bcfg.db=Database::kDatabaseVersion; bcfg.distance=maxDistance; bcfg.cpuWorkers=workers; bcfg.gpuBatch=gpuBatch; bcfg.gpuBackend=imagePipeline.gpuBackendName(); bcfg.scanImages=!control||control->scanImages; bcfg.scanVideos=!control||control->scanVideos; bcfg.cudaAvailable=imagePipeline.gpuAvailable(); bcfg.purpose=control?control->telemetryPurpose:TelemetryPurpose::UserDiagnostic;
  // B1 Minimal Adaptive Allocation: baseline capacities only. The decision
  // gates backend use exactly where policy_.gpuEnabled gated before, so
  // verdict behavior is unchanged; the shares + decision are recorded.
  auto schedTickMs = []() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
  };
  SchedulerHardware schedHw;
  schedHw.cpuThreads = std::max(1, static_cast<int>(std::thread::hardware_concurrency()));
  schedHw.gpuEnabled = policy_.gpuEnabled;
  schedHw.gpuAvailable = imagePipeline.gpuAvailable();
  schedHw.gpuComputeUnits = imagePipeline.gpuComputeUnits();
  schedHw.backendName = imagePipeline.gpuBackendName();
  // B6: the scheduler connects to Resource Mode policy (floors, hold,
  // kill band). Manual's CPU limit is enforced upstream by worker counts.
  schedHw.mode = policy_.mode;
  // B5: transfer volume per GPU unit is known from the packing layout;
  // bandwidth stays the documented coarse default until Node C measures it.
  schedHw.transferBytesPerUnit = (double)imagePipeline.gpuTransferBytesPerUnit();
  // C1: profile initial estimate. Machine-wide file beside the per-root
  // managed indexes; dormant until C2 writes the first profile (store
  // empty or unusable -> hardware baselines, behavior identical).
  // maxAge: never-stale in C1 (C3 owns the default age policy).
  // C2: Missing/Hard verdicts trigger one bounded calibration whose fresh
  // estimate applies to THIS scan (plus a re-decide); Exact/Soft reuse the
  // stored estimate without recalibrating (drift is C3's domain).
  bool profCalibrated = false;
  CalibrationResult profCalib;
  // C3: hoisted for finishScan (trigger needs path + identity + estimate).
  std::string profPath;
  ProfileIdentity profIdentity;
  // 0.9.4.185: per-type adaptive video-decode policy (AUTO HW/SW).
  // The profile holds per-type bucket decisions; unknown eligible buckets are
  // probed once on their first representative file, and actual per-type use
  // is saved back at scan finish. The 0.9.4.184 global field remains only as
  // the legacy fallback for ineligible/unknown cases.
  bool decodeProfileKnown = false;
  bool decodePreferHardware = true;
  std::vector<VideoDecodeProfile> decodeBucketsKnown;
  bool decodeIdentityUsable = false;
  {
    ProfileIdentity profCur;
    profCur.cpuModel = detectCpuModel();
    profCur.cpuThreads = schedHw.cpuThreads;
    profCur.gpuName = imagePipeline.gpuName();
    profCur.gpuBackend = imagePipeline.gpuBackendName();
    profCur.driver = imagePipeline.gpuDriverVersion();
    profCur.appVersion = bcfg.build;
    profCur.engineVersion = kEngineVersion;
    const long long nowSec = (long long)std::time(nullptr);
    ProfileStore profStore;
    profIdentity = profCur;
    if (managedIndexActive_)
      profPath = path_to_utf8(managedIndex_.directory.parent_path() / "PerformanceProfile.ini");
    ProfileMatch profVerdict = ProfileMatch::Missing;
    if (!profPath.empty() && profStore.load(profPath))
      profVerdict = profStore.classify(profCur, PerformanceProfile::kDefaultMaxAgeDays, nowSec);
    const auto& storedId = profStore.profile().identity;
    const bool decodeHwSame =
        storedId.cpuModel == profCur.cpuModel &&
        storedId.cpuThreads == profCur.cpuThreads &&
        storedId.gpuName == profCur.gpuName &&
        storedId.gpuBackend == profCur.gpuBackend &&
        storedId.driver == profCur.driver;
    decodeIdentityUsable = profStore.hasProfile() &&
        (profVerdict == ProfileMatch::Exact || profVerdict == ProfileMatch::Soft) &&
        decodeHwSame;
    if (decodeIdentityUsable) {
      if (videoDecodeProfileUsable(profStore.profile().videoDecode)) {
        decodeProfileKnown = true;
        decodePreferHardware = profStore.profile().videoDecode.preferHardware;
      }
      for (const auto& bucket : profStore.profile().videoDecodeBuckets)
        if (videoDecodeBucketUsable(bucket)) decodeBucketsKnown.push_back(bucket);
    }
    const bool profileMetricGap = profStore.hasProfile() && profileNeedsCalibration(profStore.profile(), policy_.gpuEnabled, schedHw.gpuAvailable);
    const bool needsCalibration = profVerdict == ProfileMatch::Missing || profVerdict == ProfileMatch::Hard || profVerdict == ProfileMatch::Stale || profileMetricGap;
    if (needsCalibration && !profPath.empty()) {
      // Bounded first-time calibration. Any throw or failure falls through
      // to hardware baselines: a profile must never fail a search.
      try {
        CalibrationConfig ccfg;
        ccfg.identity = profCur;
        ccfg.gpuAllowed = policy_.gpuEnabled;
        Calibrator calibrator;
        // videoGpu_ always wraps the hardware handle (policy-independent),
        // so the calibrator can tell no-device (not_available) apart from
        // user-off (not_measured) via gpuAllowed.
        profCalib = calibrator.run(ccfg, &videoGpu_);
        profCalibrated = true;
        ProfileStore writer;
        PerformanceProfile calibProfile = profCalib.profile;
        // Recalibration for a throughput gap keeps usable decode probes
        // (legacy global and per-type); Hard/Missing/Stale must not inherit.
        if (decodeIdentityUsable) {
          if (decodeProfileKnown) calibProfile.videoDecode = profStore.profile().videoDecode;
          if (!profStore.profile().videoDecodeBuckets.empty())
            calibProfile.videoDecodeBuckets = profStore.profile().videoDecodeBuckets;
        }
        writer.setProfile(std::move(calibProfile));
        // GPT Fix / C4.1: incomplete retry never overwrites an existing profile.
        const bool candidateComplete = calibrationUsableForUpdate(profCalib) || (!profStore.hasProfile() && profCalib.attempted && profCalib.failedStage.empty());
        if(candidateComplete) writer.save(profPath);
        // Failed/incomplete candidates are never scheduler baselines. A
        // non-stale existing profile may still be reused; stale profiles
        // deliberately fall back to hardware until a usable candidate exists.
        InitialEstimate est;
        if(candidateComplete) {
          est = writer.initialEstimate(profCur, PerformanceProfile::kDefaultMaxAgeDays, nowSec);
        } else if(profStore.hasProfile() && profVerdict != ProfileMatch::Stale) {
          est = profStore.initialEstimate(profCur, PerformanceProfile::kDefaultMaxAgeDays, nowSec);
        }
        if (est.cpuKnown && est.gpuKnown) {
          schedHw.profileBaselineKnown = true;
          schedHw.profileBaselineCpu = est.cpu;
          schedHw.profileBaselineGpu = est.gpu;
        }
      } catch (...) {
        profCalibrated = false;
      }
    } else if (!profPath.empty()) {
      const InitialEstimate est = profStore.initialEstimate(profCur, PerformanceProfile::kDefaultMaxAgeDays, nowSec);
      if (est.cpuKnown && est.gpuKnown) {
        schedHw.profileBaselineKnown = true;
        schedHw.profileBaselineCpu = est.cpu;
        schedHw.profileBaselineGpu = est.gpu;
      }
    }
  }
  // 0.9.4.185: hand per-type decode policy to video workers. Unknown eligible
  // buckets get one bounded HW-vs-SW probe; CPU-only/GPU-off forces software.
  videoEngine_.setAdaptiveDecodeConfig(policy_.gpuEnabled, decodeBucketsKnown,
                                       decodeProfileKnown, decodePreferHardware);
  scheduler_.reset();
  schedCpuWin_.clear();
  schedGpuWin_.clear();
  // B3: live system load via the existing sampler (CPU delta needs one
  // priming call; GPU % is cached 3 s inside the sampler, so the 2 s
  // re-evaluation cadence costs no extra nvidia-smi spawn).
  SystemLoadMonitor schedLoadmon;
  schedLoadmon.sample();
  auto refreshSchedLoad = [&]() {
    const SystemLoad sl = schedLoadmon.sample();
    schedHw.cpuLoadKnown = true; schedHw.cpuLoad = sl.cpuPercent;
    schedHw.gpuLoadKnown = sl.gpuPercent >= 0;
    schedHw.gpuLoad = sl.gpuPercent >= 0 ? sl.gpuPercent : 0;
    schedHw.memKnown = true; schedHw.memPressure = sl.memoryPercent;
  };
  refreshSchedLoad();
  scheduler_.decide(schedHw);
  // B7 binding: no cached gpuUse flag. Every phase reads the CURRENT
  // published decision after re-evaluating, so execution follows the
  // scheduler (stability-guaranteed by B4 hold + B6 kill band). A cached
  // bool here would silently pin the scan-start verdict (review finding).
  auto schedUseGpuNow = [&]() { return scheduler_.lastDecision().gpuUsed; };
  const bool telemetryOn = !control || control->telemetryEnabled;
  // 0.9.4.134: fast-rescan snapshot (ScanControl::fastRescan). Row comparison
  // below drops the quick-hash term when set; the walk then never opened the
  // file (skipQuickHash), so the hash field is empty and must not be compared.
  const bool fastRescan = control && control->fastRescan;
  bcfg.detail = telemetryOn;
  bcfg.fastRescan = fastRescan;
  telemetry_.start(bcfg);
  // 0.9.4.81: carry the analyze mode into the detailed-log JSON (analyze.mode),
  // alongside the msf_scan.log scanAnalyzeMode= line.
  telemetry_.setAnalyzeModeKey(analyzeModeKey(analyzeMode));
  // D8a: attach the identity of the bytes under this root so a later reader
  // can tell "same data" from "same path". A missing or unreadable root
  // records not_available/failed instead of a zero. This is telemetry only
  // and never influences scan behavior.
  // The fingerprint reads every file fully, so on a large dataset it is minutes
  // of disk I/O. It must honor the same stop request as the walk, or Stop is
  // dead until the whole dataset has been hashed. Telemetry-only: a cancelled
  // fingerprint never influences scan behavior.
  // Phase tracking for cancellation diagnosis. Each setPhase marks entry, but a
  // phase advances only while no cancel is outstanding: once Stop has landed,
  // the recorded phase freezes at where the scan actually was, instead of
  // marching to "analyze" while unwinding. Phases: fingerprint, walk, analyze.
  const auto cancelRequested = [&] {
    return control && control->cancel.load(std::memory_order_relaxed);
  };
  // NOTE: the dataset fingerprint used to run here, before the walk. That put
  // a telemetry-only full-dataset hash in front of all productive work, so on
  // huge datasets nothing was indexed for minutes/hours. It now runs after
  // match/group computation, right before finishScan (see below).
  if(telemetryOn) telemetry_.startSampler([this](){ return gpuActive_.load(std::memory_order_relaxed); });
  if(control) telemetry_.addRevalidateMs(control->revalidateMs);
  // C2: record the calibration run that fed this scan (if any). Skipped
  // runs leave the section not_measured, which is the honest record.
  if (profCalibrated) telemetry_.calibration() = profCalib.telemetry;
  // Cluster count consumed by finishScan below (computed after analyze).
  std::size_t clusterGroups = 0;
  auto finishScan=[&](ScanTerminal terminal)->SearchReport{
    const bool completed=(terminal==ScanTerminal::Completed);
    // Node A: cancelled/partial benchmarks stay distinguishable from clean
    // completions; file progress separates started/completed/remaining.
    // The terminal reason is explicit per return path: a failure that happens
    // before a later Stop still reports Failed, never Cancelled.
    if(terminal==ScanTerminal::Cancelled) telemetry_.setCancelled("cancelled");
    else if(terminal==ScanTerminal::Failed) telemetry_.setFailed("", "failed");
    // C3: opportunistic recalibration. Only on completed scans fed by a
    // profile, only after K consecutive deviating scans, only with a
    // candidate that agrees with live observation. Failures and
    // inconsistencies keep the existing profile; nothing here can fail
    // the scan (bounded probes, swallowed errors).
    if (completed && schedHw.profileBaselineKnown && !profPath.empty()) {
      try {
        const double nowS = std::chrono::duration<double>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        const double liveCpu = schedCpuWin_.rate(nowS);
        const double liveGpu = schedGpuWin_.rate(nowS);
        ProfileStore rs;
        if (liveCpu > 0 && liveGpu > 0 && rs.load(profPath)) {
          const double baseCpu = schedHw.profileBaselineCpu;
          const double baseGpu = schedHw.profileBaselineGpu;
          if (recalTracker_.feed(liveCpu, liveGpu, baseCpu, baseGpu, rs.profile().id)) {
            CalibrationConfig ccfg;
            ccfg.identity = profIdentity;
            ccfg.gpuAllowed = policy_.gpuEnabled;
            Calibrator rc;
            const CalibrationResult cand = rc.run(ccfg, &videoGpu_);
            const bool candOk = calibrationUsableForUpdate(cand);
            if (candOk) {
              PerformanceProfile upd = rs.profile();
              const double oldConf = upd.confidence;
              const bool consistent = DeviationTracker::candidateConsistent(
                  cand.profile.cpuThroughput.value, cand.profile.gpuThroughput.value,
                  liveCpu, liveGpu, DeviationPolicy{}.consistencyTol);
              if (consistent) {
                upd.cpuThroughput = cand.profile.cpuThroughput;
                upd.gpuThroughput = cand.profile.gpuThroughput;
                if (cand.profile.gpuBatchThroughput.state == MeasureState::Measured)
                  upd.gpuBatchThroughput = cand.profile.gpuBatchThroughput;
                upd.confidence = std::min(DeviationPolicy{}.confidenceMax,
                                          oldConf + DeviationPolicy{}.confidenceStep);
                upd.lastUpdate = {"recalibration_consistent", upd.id, oldConf, upd.confidence, true};
              } else {
                upd.confidence = std::max(DeviationPolicy{}.confidenceMin,
                                          oldConf - DeviationPolicy{}.confidenceStep);
                upd.lastUpdate = {"recalibration_inconsistent", upd.id, oldConf, upd.confidence, true};
              }
              ProfileStore writer;
              writer.setProfile(std::move(upd));
              writer.save(profPath); // ignored: affects future runs only
            }
            // !candOk (failed calibration): existing profile untouched.
          }
        }
      } catch (...) {
        // Recalibration must never fail a scan.
      }
    }
    // "pending" must not include files that settled as analysis failures: they are
    // accounted for separately as a failed state, not as work still outstanding.
    const std::size_t pending = (r.scanned > r.analyzed + r.failed) ? r.scanned - r.analyzed - r.failed : 0;
    // 0.9.4.185: persist per-type probe results and last-scan actual decode
    // use into the machine-wide PerformanceProfile.ini. Probe failures,
    // ineligible tiny/short files and explicit env overrides leave stored
    // bucket policies untouched; a profile update never fails a scan.
    if (!profPath.empty()) {
      try {
        std::vector<VideoDecodeProbeResult> probes = videoEngine_.takeDecodeProbeResults();
        std::vector<std::pair<std::string, VideoDecodeBucketUsage>> usage =
            videoEngine_.takeDecodeBucketUsage();
        // A cancelled/failed scan may carry partial use totals; keep its
        // valid probe results (they are complete measurements) but do not
        // overwrite last-scan actual-use stats with partial work.
        if (!completed) usage.clear();
        if (!probes.empty() || !usage.empty()) {
          ProfileStore writer;
          PerformanceProfile p;
          if (!writer.load(profPath)) {
            p.identity = profIdentity;
            p.id = ProfileStore::deriveId(p.identity);
          } else {
            p = writer.profile();
          }
          // If CPU/GPU/threads/driver identity changed, stored decode
          // buckets were intentionally not reused. After re-probing for this
          // machine, refresh those hardware identity fields so the new
          // buckets are reusable next scan (app/engine drift stays Soft).
          if (p.identity.cpuModel != profIdentity.cpuModel ||
              p.identity.cpuThreads != profIdentity.cpuThreads ||
              p.identity.gpuName != profIdentity.gpuName ||
              p.identity.gpuBackend != profIdentity.gpuBackend ||
              p.identity.driver != profIdentity.driver) {
            p.identity.cpuModel = profIdentity.cpuModel;
            p.identity.cpuThreads = profIdentity.cpuThreads;
            p.identity.gpuName = profIdentity.gpuName;
            p.identity.gpuBackend = profIdentity.gpuBackend;
            p.identity.driver = profIdentity.driver;
            p.id = ProfileStore::deriveId(p.identity);
          }
          auto findBucket = [&](const std::string& key) -> VideoDecodeProfile* {
            for (auto& bucket : p.videoDecodeBuckets)
              if (bucket.key == key) return &bucket;
            return nullptr;
          };
          const long long nowSec = (long long)std::time(nullptr);
          for (const auto& probe : probes) {
            if (!probe.valid || probe.key.empty()) continue;
            VideoDecodeProfile* bucket = findBucket(probe.key);
            if (!bucket) {
              p.videoDecodeBuckets.push_back(VideoDecodeProfile{});
              bucket = &p.videoDecodeBuckets.back();
              bucket->key = probe.key;
            }
            bucket->measured = true;
            bucket->preferHardware = probe.preferHardware;
            bucket->parityOk = probe.parityOk;
            bucket->backend = probe.backend;
            bucket->probeFrames = probe.frames;
            bucket->probeRuns = probe.runs;
            bucket->hwProbeMs = probe.hwMs;
            bucket->swProbeMs = probe.swMs;
            bucket->hwFps = probe.hwFps;
            bucket->swFps = probe.swFps;
            bucket->measuredAt = nowSec;
          }
          for (const auto& kv : usage) {
            VideoDecodeProfile* bucket = findBucket(kv.first);
            if (!bucket) continue; // actual-use stats only enrich a known policy bucket
            bucket->lastScanFiles = kv.second.files;
            bucket->lastScanHwFiles = kv.second.hwFiles;
            bucket->lastScanHwFallbacks = kv.second.hwFallbacks;
            bucket->lastScanHwDecodeMs = kv.second.hwDecodeMs;
            bucket->lastScanSwDecodeMs = kv.second.swDecodeMs;
          }
          std::sort(p.videoDecodeBuckets.begin(), p.videoDecodeBuckets.end(),
                    [](const VideoDecodeProfile& a, const VideoDecodeProfile& b) {
                      return a.key < b.key;
                    });
          writer.setProfile(std::move(p));
          writer.save(profPath);
        }
      } catch (...) {
        // A profile update must never fail a scan.
      }
    }
    telemetry_.setFileProgress(r.scanned, r.analyzed, pending);
    // B1: record the scheduler decision (initial == current; live adjustment
    // arrives in B2+). Fallbacks accumulate image + video backend fallbacks.
    // B2: current capacities are the observed image/sec rates when both
    // backends reported recently, else the baselines.
    // C2: initial capacities are the baseline tier in force (profile pair
    // when a usable profile fed this scan, else hardware proxies).
    {
      const SchedulerDecision sd = scheduler_.lastDecision();
      SchedulerTelemetry& st = telemetry_.scheduler();
      st.markMeasured();
      CpuGpuScheduler::baseCapacities(schedHw, st.initialCpuCapacity, st.initialGpuCapacity);
      scheduler_.currentCapacities(st.currentCpuCapacity, st.currentGpuCapacity);
      st.cpuWorkShare = sd.cpuShare;
      st.gpuWorkShare = sd.gpuShare;
      st.adjustmentCount = scheduler_.adjustments();
      st.throttlingEvents = 0; // B4+: hysteresis/policy events
      st.externalLoadThrottling = scheduler_.throttles();
      st.selectedBackend = sd.backend;
      st.backendFallbacks = (std::uint64_t)r.gpuFallbackImages + telemetry_.videoGpuFallbacks();
    }
    // Per-kind user-facing summary. r.* per-kind fields were populated at each
    // return point (scanned/analyzed) and at the cluster block (pairs/groups/
    // dupFiles, zero when matching never completed). Telemetry mirrors them
    // so the GUI summary and the JSON agree by construction.
    telemetry_.setKindScanned(r.imgScanned, r.vidScanned);
    telemetry_.setMatchBreakdown(r.imgPairs, r.imgGroups, r.imgDupFiles,
                                 r.vidPairs, r.vidGroups, r.vidDupFiles);
    if(telemetryOn){
      // 0.9.4.197: report the forced-partial files that are present in the
      // current successful video set (persisted across unchanged rescans).
      std::unordered_set<std::string> currentVideos;
      currentVideos.reserve(files_.size()*2+1);
      for(const auto& f:files_) if(f.kind==MediaKind::Video) currentVideos.insert(f.path);
      std::vector<std::string> forced;
      for(const auto& p:forcedPartialVideos) if(currentVideos.count(p)) forced.push_back(p);
      std::sort(forced.begin(), forced.end());
      telemetry_.setForcedPartialFiles(forced);
    }
    telemetry_.finalize(completed, r.scanned, r.analyzed, r.unchanged, r.candidates, r.matches.size(), clusterGroups, r.candidateReductionPercent, gpuImagesProcessed_.load(std::memory_order_relaxed), r.gpuFallbackImages);
    return r;
  };
  bool telemetryWalkTimed=false;
 const std::string excl = managedIndexActive_ ? path_to_utf8(managedIndex_.directory.parent_path()) : std::string{};
  std::size_t done=0, scanned=0, nAdded=0, nModified=0, nUnchanged=0, nRemoved=0, nFailed=0;
  std::size_t nImgScanned=0, nVidScanned=0, nImgAnalyzed=0, nVidAnalyzed=0;
  std::size_t nImgPairs=0, nVidPairs=0;
  // 0.9.4.129: image pairs emitted ONLY by the live pass (Hybrid's both-changed
  // set). Kept separately because r.groups / st.groups count final-pass pairs;
  // the report must add these back so AB and A/B modes report the same pair
  // totals for the same dataset (the report's "groups" field is a pair count).
  std::size_t nLiveImgPairs=0;
 std::unordered_set<std::string> seen; seen.reserve(old.size()*2+1024);
 // Video-scope admission evidence for the sampling-generation stamp. `seen`
 // above is deletion detection / walker presence (ignored and out-of-scope
 // files are recorded there too), so it must NOT decide generation scope.
 // A path lands here only after passing the ignored check, the media-scope
 // check, and the actual scanned/video admission boundary below.
 std::unordered_set<std::string> videoScopeSeen; videoScopeSeen.reserve(old.size()+256);
  std::unordered_map<std::string,FileState> currentByPath;
  // 0.9.4.81: paths admitted for (re)analysis this scan (added/modified). Used
  // by Live (A) and Hybrid (A+B) to restrict the final pass to pairs that can
  // produce NEW verdicts; unchanged-vs-unchanged pairs come from the persisted
  // match set (engine-version revalidated at scan start). Unused by Sequential.
  std::unordered_set<std::string> changedPaths;
  ScanPipeline livePipe;
  const bool liveMatch = control && (bool)control->onMatch;
  // 0.9.4.130: match-set completeness baseline (one-time self-heal). A/AB
  // trust the stored pair set for unchanged files, but 0.9.4.81-0.9.4.129
  // could not persist live pairs, so indexes written by them hold an
  // incomplete (often empty) set while every file is already unchanged -- A/AB
  // then compute nothing and keep showing 0 results forever. When this index
  // has no baseline for the current engine, this scan runs one full-coverage
  // pass (like Sequential: changedPtr=nullptr, live streaming off) and stamps
  // the baseline after a completed pass. Sequential always runs that pass.
  const std::string baselineVersion = db_.matchBaseline();
  // 0.9.4.154 (D1 crash marker): the worker passes the PRE-EXISTING marker
  // state explicitly via ScanControl::forceFullPass (a leftover means the previous run
  // died mid-scan). The scan must NOT read the key itself here: the worker
  // just set it for crash protection, and seeing its own mark would force
  // a full pass on every scan.
  const bool baselineFullPass =
      analyzeMode!=AnalyzeMode::Sequential && (baselineVersion!=kEngineVersion || (control && control->forceFullPass));
  // 0.9.4.129: live streaming runs only in the modes that own it. Sequential
  // (B) verifies AFTER the walk (analyze_mode.h) and its final pass emits
  // every pair, so feeding the live pipe there would double-emit each
  // both-changed pair into takePending()/matchesBatch (walker_queue_test pins
  // the exact pending set; the GUI's union-find tolerates duplicates but
  // streaming consumers must not see them). Live (A) and Hybrid (AB) own the
  // live pass; in AB the final pass skips both-changed image pairs, so the
  // two streams are disjoint by construction. The one-time baseline pass is
  // B-equivalent: it verifies everything in the final pass, so live feeding
  // would only duplicate work and stream entries.
  const bool liveStreamActive =
      liveMatch && analyzeMode!=AnalyzeMode::Sequential && !baselineFullPass;
  // 0.9.4.129: telemetry linkage for live-streamed matches. Hybrid's final
  // pass skips both-changed image pairs because the live pass owns them, so
  // those emissions must feed the same per-kind pair/group stats here;
  // otherwise an AB scan reports pairs/groups 0 in the detailed log while the
  // GUI shows the live results (the exact field report this fix answers).
  // Path-keyed union-find: live matches arrive during the walk (pre-rebuild
  // indices) and final matches after it (rebuilt indices), so paths are the
  // only common identity, and the GUI's own union-find merges the same two
  // streams the same way (a live pair and a final pair can share a file).
  // Image pairs only: the final pass never skips both-changed video pairs
  // (temporal stays exclusive to it), so videos are counted there once in
  // every mode and would otherwise double-count here.
  const bool livePairsOwned =
      liveMatch && analyzeMode==AnalyzeMode::Hybrid && !baselineFullPass;
  std::unordered_map<std::string,std::string> tlParent;
  std::unordered_map<std::string,char> tlKind; // 'i' image / 'v' video
  auto tlFind=[&](const std::string& p)->std::string{
   std::string r=p;
   for(;;){ auto rt=tlParent.find(r); if(rt==tlParent.end()||rt->second==r) break; r=rt->second; }
   std::string c=p; // path compression keeps chains from re-walking
   while(c!=r){ auto ct=tlParent.find(c); if(ct==tlParent.end()||ct->second==r) break; const std::string nxt=ct->second; ct->second=r; c=nxt; }
   return r;
  };
  auto tlUnion=[&](const std::string& a,const std::string& b,bool vid){
   tlParent.emplace(a,a); tlKind.emplace(a,vid?'v':'i');
   tlParent.emplace(b,b); tlKind.emplace(b,vid?'v':'i');
   const std::string ra=tlFind(a), rb=tlFind(b);
   if(ra!=rb) tlParent[ra]=rb;
  };
  auto liveEmit=[&](const MediaMatch& m){
   if(!control || !control->onMatch) return;
   const auto& lf=livePipe.files();
   if(m.left>=lf.size()||m.right>=lf.size()) return;
   SearchMatch sm{lf[m.left].path,lf[m.right].path,m.percent};
   sm.contentIdentical=m.contentIdentical;
   control->onMatch(sm);
   if(livePairsOwned && lf[m.left].kind==MediaKind::Image){
     // Report fields (r.*) are telemetry-independent by contract; only the
     // recorder call is gated.
     ++nLiveImgPairs;
     ++nImgPairs;
     tlUnion(lf[m.left].path,lf[m.right].path,false);
     if(telemetryOn) telemetry_.addStreamedMatch();
   }
  };
 std::vector<FileState> changedVideos;
  std::vector<std::string> imageBatch; imageBatch.reserve(gpuBatch);
  // 0.9.4.180 (P2 async dispatch): rolling video job state. Jobs are kept in
  // changedVideos; videoNext is the next unsubmitted index.
  // 0.9.4.182: video builds are deferred until the walk input is complete so
  // the rolling window can dispatch largest files first (size-based LPT).
  std::size_t videoNext=0;
  std::vector<ActiveVideoJob> activeVideoJobs;
  std::vector<VideoGroupStat> videoGroups;
  bool videoWindowOpen=false;
  std::chrono::steady_clock::time_point videoWindowT0{};
  bool videoInputComplete=false;
  bool videoOrderFinalized=false;
  auto finalizeVideoOrder=[&](){
    if(videoOrderFinalized) return;
    videoOrderFinalized=true;
    std::sort(changedVideos.begin(),changedVideos.end(),
      [](const FileState&a,const FileState&b){
        if(a.size!=b.size) return a.size>b.size;
        return a.path<b.path;
      });
    // 0.9.4.185: classify pending video types and run isolated per-type decode
    // probes before any video worker starts. Metadata-only pass; one eligible
    // representative per unknown bucket. Never fails the scan.
    std::vector<std::string> paths;
    paths.reserve(changedVideos.size());
    for(const auto& v: changedVideos) paths.push_back(v.path);
    videoEngine_.prepareAdaptiveDecode(paths, control ? &control->cancel : nullptr);
  };
  std::size_t videoStartsSinceCheckpoint=0;
  std::exception_ptr videoWorkerException;
  // D3-Minimal: bounded walker queue (test override or production default).
  WalkerQueue queue(control && control->walkerQueueCapacity ? control->walkerQueueCapacity
                                                            : WalkerQueue::kDefaultCapacity);
  telemetry_.setWalkerCapacity(queue.capacity());
  std::atomic_bool walkDone{false};
 // Set when the walker thread caught an exception (e.g. a resource failure in
 // the parallel hash fan-out). The consumer turns it into a recorded `failed`
 // scan instead of letting an exception escape the walker thread, where it
 // would hit std::terminate -> abort (0xC0000409).
  std::atomic_bool walkError{false};
  std::atomic_bool walkAbort{false};
 bool failed=false, cancelled=false, walkCompleted=false;
 std::size_t lastCommitDone=0, lastCommitScanned=0;
 // Checkpoints persist completed work so interruption (cancel/crash) never
 // loses the file list: commit every 500 analyzed files, and the walk
 // skeleton rows are covered by the scanned-based trigger in processOne.
  auto checkpoint=[&]()->bool{
   if(!db_.commitTransaction()){ db_.rollbackTransaction(); return false; }
   if(!db_.beginTransaction()) return false;
   lastCommitDone=done; lastCommitScanned=scanned;
   return true;
  };
  // Wall clock (UTC ms, stored in file_trace) vs steady clock (durations,
  // watchdog). The msf_scan.log prefix already carries local wall time.
  auto wallMs=[]()->std::int64_t{
   return (std::int64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
     std::chrono::system_clock::now().time_since_epoch()).count(); };
  auto steadyMs=[]()->std::int64_t{
   return (std::int64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
     std::chrono::steady_clock::now().time_since_epoch()).count(); };
  // Files slower than this get a slowFile backend-log line with their full
  // timing triple (admitted/started/finished). Failures always log.
  constexpr std::int64_t kSlowFileMs = 30000;
  // Stall watchdog (0.9.4.78): diagnose any 10-minute completion silence with
  // a full state snapshot; cancel only bounded image-batch stalls. Test
  // override via MSF_TEST_WATCHDOG_MS (milliseconds, floor 1000).
  std::int64_t watchdogMs = 10LL*60*1000;
  if(const char* wenv=std::getenv("MSF_TEST_WATCHDOG_MS")){
   try{ watchdogMs=std::stoll(wenv); }catch(...){}
   if(watchdogMs<1000) watchdogMs=1000;
  }
  StallWatchdog watchdog(watchdogMs);
  watchdog.noteActivity(steadyMs());
  std::string wdPhase="init";
  // Producer admission counter lives here (not at the walker) so the
  // watchdog helpers above can observe producer liveness.
  std::size_t walkRead = 0;
  StallUnit wdUnit; wdUnit.kind="walk";
  auto beginWdUnit=[&](const std::string& kind,const std::vector<std::string>& sample,
                      std::size_t total){
   StallUnit u; u.kind=kind; u.samplePaths=sample; u.total=total;
   watchdog.beginUnit(u,steadyMs()); wdUnit=u; wdUnit.startedSteadyMs=steadyMs(); };
  auto slowFileLog=[&](const std::string& kind,const std::string& path,
                       std::int64_t admitted,std::int64_t started,std::int64_t finished,
                       const std::string& outcome){
   const std::int64_t el=finished>=started?finished-started:0;
   if(outcome!="failed" && el<kSlowFileMs) return;
   msf::backendLogLine(std::string("slowFile kind=")+kind+" path="+path+
     " admittedMs="+std::to_string(admitted)+" startedMs="+std::to_string(started)+
     " finishedMs="+std::to_string(finished)+" elapsedMs="+std::to_string(el)+
     " outcome="+outcome); };
  // Fires the watchdog decision and logs the snapshot. Returns true when the
  // verdict is Cancel (caller unwinds as a normal cancel).
  // Producer-side stalls get their own diagnose branch: a starved consumer
  // (empty queue, walker alive) is healthy idling, but a walker that admits
  // nothing for a full threshold is itself stuck (e.g. a kernel-hung file
  // read) and is logged with its own snapshot. Walker stalls never cancel:
  // a kernel-stuck thread cannot be reached cooperatively anyway.
  std::size_t lastWalkReadSeen = 0;
  std::int64_t lastProducerMs = steadyMs();
  auto checkWatchdog=[&]()->bool{
   const std::int64_t now=steadyMs();
   if(control && control->pause.load(std::memory_order_relaxed)){
    watchdog.noteActivity(now); lastProducerMs=now; return false; }
   if(queue.empty() && !walkDone.load(std::memory_order_relaxed)){
    if(walkRead!=lastWalkReadSeen){ lastWalkReadSeen=walkRead; lastProducerMs=now; }
    else if(now-lastProducerMs>=watchdogMs){
     const std::int64_t pstalled=now-lastProducerMs;
     lastProducerMs=now;
     msf::backendLogLine(std::string("WATCHDOG action=diagnosed stalledMs=")+
       std::to_string(pstalled)+" phase="+wdPhase+" walker=stuck-reading"
       " admitted="+std::to_string(walkRead));
    }
    watchdog.noteActivity(now); return false;
   }
   const auto v=watchdog.check(now);
   if(v==StallWatchdog::None) return false;
   StallState st; st.phase=wdPhase;
   st.stalledMs=now-watchdog.lastActivityMs();
   st.queueDepth=queue.size(); st.walkerDone=walkDone.load(std::memory_order_relaxed);
   st.walkerBlockedTicks=telemetry_.walkBlockedTicks();
   st.walkerStarvedTicks=telemetry_.walkStarvedTicks();
   st.scanned=scanned; st.completed=(std::size_t)(r.analyzed+r.failed);
   st.unit=wdUnit; st.unitElapsedMs=now-wdUnit.startedSteadyMs;
   if(v==StallWatchdog::Cancel){
    msf::backendLogLine(StallWatchdog::buildReport(st,"cancelling-image-batch"));
    if(control) control->cancel.store(true);
    cancelled=true; return true;
   }
   msf::backendLogLine(StallWatchdog::buildReport(st,"diagnosed"));
   return false; };
 // Images are the CUDA-accelerated path. Decode on CPU, pack normalized 32x32
 // grayscale frames, then hash them in bounded GPU batches. If CUDA is absent,
 // MediaPipeline transparently executes the same CPU pHash reference path.
 // Single DB connection: only this thread touches db_/files_/r.
   auto processImageBatch=[&](std::vector<std::string>& batch)->bool{
   // Crash-frontier durability (0.9.4.76): commit admission skeleton rows
   // BEFORE the heavy parallel batch work. A kill/AV mid-batch then leaves
   // the admitted-but-unanalyzed frontier (fingerprint 0, not failed)
   // committed, and the pendingAnalysis rule retries it on the next scan.
   // Without this entry checkpoint the whole open transaction rolls back and
   // the frontier is invisible (proven by a 0xC0000005 crash with zero
   // completions and zero fingerprint-0 rows).
   if(!checkpoint()) return false;
   // Trace + watchdog unit (0.9.4.78): stamp heavy-work start for every batch
   // file (same transaction as the entry checkpoint above) and arm the stall
   // unit. Sample capped at 8 paths for log lines.
   {
    const std::int64_t sms=wallMs();
    std::vector<std::string> sample;
    for(std::size_t i=0;i<batch.size()&&sample.size()<8;++i) sample.push_back(batch[i]);
    for(const auto& p:batch) db_.traceStart(p,sms);
    beginWdUnit("images",sample,batch.size());
   }
   // Commit the starts too: a fault inside the batch below rolls back to
   // THIS point, leaving startedMs durable (proven by scan_crash_frontier).
   // Without it the starts vanish with the batch and only admittedMs survives.
   if(!checkpoint()) return false;
   std::int64_t batchEntryWall=wallMs();
   // Test-only fault injection (0.9.4.76): deterministic mid-batch failure
   // AFTER the entry checkpoint, proving skeleton durability across unwind.
   // Production code never sets this variable, so the branch is dead
   // otherwise (same pattern as MSF_TEST_THROW_WALKER).
   if(std::getenv("MSF_TEST_THROW_BATCH")) throw std::runtime_error("MSF_TEST_THROW_BATCH");
   const auto bt0=std::chrono::steady_clock::now();
   // B1 re-evaluation point (existing phase boundary; no topology change).
   // B2: refresh observed image-path rates first (unknown until 2+ batches).
   // B3: refresh live loads alongside (cheap: GPU % cached in the sampler).
   refreshSchedLoad();
   {
     const double nowS = std::chrono::duration<double>(bt0.time_since_epoch()).count();
     const double cpuR = schedCpuWin_.rate(nowS), gpuR = schedGpuWin_.rate(nowS);
     schedHw.cpuRateKnown = cpuR >= 0; schedHw.cpuRate = cpuR >= 0 ? cpuR : 0;
     schedHw.gpuRateKnown = gpuR >= 0; schedHw.gpuRate = gpuR >= 0 ? gpuR : 0;
   }
   scheduler_.maybeReevaluate(schedHw, (long long)schedTickMs());
   auto results=imagePipeline.imageBatch(batch,schedUseGpuNow(),gpuBatch,&gpuActive_,telemetryOn?&telemetry_:nullptr,recoverBroken);
   telemetry_.addImageStageMs(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-bt0).count());
   // B2: attribute completed images to the backend that hashed them.
   // Coarse by design (batch wall includes shared CPU work); video-side
   // throughput belongs to Node C/E. Feeds the next re-evaluation.
    {
      const double nowS = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
      std::size_t cpuN = 0, gpuN = 0;
      for (const auto& ir : results) {
        if (!ir.ok) continue;
        if (ir.usedGpu) ++gpuN; else ++cpuN;
      }
      if (cpuN > 0) schedCpuWin_.add(nowS, (double)cpuN);
      if (gpuN > 0) schedGpuWin_.add(nowS, (double)gpuN);
    }
  for(auto& ir:results){
   FileState x; auto it=currentByPath.find(ir.path);
   if(it==currentByPath.end()) continue;
   x=it->second; x.kind=(int)MediaKind::Image; x.mirrorFingerprint=ir.mirrorFingerprint; x.crop4x3=ir.crops.a4x3; x.crop1x1=ir.crops.a1x1; x.crop9x16=ir.crops.a9x16; x.mirrorCrop4x3=ir.crops.mirrorA4x3; x.mirrorCrop1x1=ir.crops.mirrorA1x1; x.mirrorCrop9x16=ir.crops.mirrorA9x16; if(ir.usedGpu) ++r.gpuImages; if(ir.gpuFallback) ++r.gpuFallbackImages;
   if(ir.ok){
    x.fingerprint=ir.fingerprint; x.analysisFailed=false;
    if(ir.usedGpu) gpuImagesProcessed_.fetch_add(1,std::memory_order_relaxed);
    if(!db_.upsert(x)){ return false; }
    ++r.analyzed; ++nImgAnalyzed; analyzedCount_.fetch_add(1, std::memory_order_relaxed);
    // Outcome-time classification: the file now has a real fingerprint, so
    // reporting it as added/modified is finally backed by a usable index row.
    if(oldByPath.find(x.path)==oldByPath.end()) ++nAdded; else ++nModified;
    MediaFile mf{x.path,MediaKind::Image,x.size,(std::uint64_t)x.modified,x.fingerprint,x.mirrorFingerprint,x.crop4x3,x.crop1x1,x.crop9x16,x.mirrorCrop4x3,x.mirrorCrop1x1,x.mirrorCrop9x16,0.0}; mf.quickHash=x.quickHash; files_.push_back(mf); if(liveStreamActive) livePipe.addAndMatch(mf,maxDistance,liveEmit);
   } else {
    // Analysis ran and produced nothing. Record that outcome on the row so the
    // next scan sees a settled state instead of re-queuing it forever, and count
    // it as `failed` rather than as a successful add/modify.
    x.fingerprint=0; x.analysisFailed=true;
    if(!db_.upsert(x)){ return false; }
    ++nFailed;
    r.failedImagePaths.push_back(x.path);
    if(telemetryOn){
      std::error_code fec;
      const auto fsz=std::filesystem::file_size(path_from_utf8(x.path),fec);
      telemetry_.addFailedFile(false, x.path,
        fec ? std::string("read failed")
            : (fsz==0 ? std::string("empty file") : std::string("decode/analysis failed")), 0.0);
    }
   }
   // Settlement trace (0.9.4.78): finished timestamp + outcome ride the same
   // transaction as the upsert above. Slow files log their full timing triple.
   { const std::int64_t fms=wallMs();
     const std::string oc=x.analysisFailed?"failed":"analyzed";
     db_.traceFinish(x.path,fms,oc);
     watchdog.noteActivity(steadyMs());
     const std::int64_t admitted=db_.traceAdmitted(x.path);
     slowFileLog("image",x.path,admitted,batchEntryWall,fms,oc); }
   ++done; if(control&&control->progress)control->progress(done,scanned,x.path);
   if(ir.hasColorThumb) putColorThumb(ir.path, ir.colorThumb.width, ir.colorThumb.height, std::move(ir.colorThumb.bgra));
  }
  if(done-lastCommitDone>=500){ if(!checkpoint()) return false; }
  return true;
 };
  // 0.9.4.180 (P2 async video dispatch): continuous rolling worker window.
  // The previous implementation started videos in fixed waves of `workers`
  // and joined the whole wave before starting the next. The 1,000-file trace
  // showed 4,355.6 s of file work over 989.9 s of wave wall (4.40/9 active on
  // average): a slow file in each wave idled every other worker. Here a
  // completed job frees its slot for the next admitted video immediately while
  // keeping at most `workers` builds in flight and the same main-thread-only
  // DB/telemetry settlement, cancel persistence, and group checkpoints.
  auto prepareVideoGroup=[&](std::size_t group)->bool {
    if(group>=videoGroups.size()) videoGroups.resize(group+1);
    if(videoGroups[group].prepared) return true;
    const std::size_t begin=group*static_cast<std::size_t>(workers);
    const std::size_t end=std::min(changedVideos.size(),begin+static_cast<std::size_t>(workers));
    if(begin>=changedVideos.size()) return false;
    // Wait for a full group during the walk; the final partial group is
    // prepared once walker input is complete. This keeps the old wave's
    // crash-frontier durability exactly (skeletons committed before any
    // build starts, trace starts committed before heavy work) while never
    // waiting for the previous group's jobs to finish.
    if(!videoInputComplete && end-begin<static_cast<std::size_t>(workers)) return false;
    if(!checkpoint()){ failed=true; return false; }
    refreshSchedLoad();
    scheduler_.maybeReevaluate(schedHw, (long long)schedTickMs());
    std::vector<std::string> sample;
    for(std::size_t k=begin;k<end&&sample.size()<8;++k) sample.push_back(changedVideos[k].path);
    beginWdUnit("videos",sample,end-begin);
    videoGroups[group].prepared=true;
    return true;
  };
  auto launchVideoJob=[&](std::size_t idx)->bool {
    if(failed || cancelled || idx>=changedVideos.size()) return false;
    if(control && control->pause.load(std::memory_order_relaxed)) return false;
    const std::size_t group=idx/static_cast<std::size_t>(workers);
    if(group>=videoGroups.size() || !videoGroups[group].prepared) return false;
    const FileState x=changedVideos[idx];
    const bool useGpu=schedUseGpuNow();
    // Stamp heavy-work start when a slot actually launches the job (queue wait
    // is not build time), and commit starts at worker-grained cadence so a
    // crash leaves at most one group of trace starts uncommitted.
    db_.traceStart(x.path,wallMs());
    ++videoStartsSinceCheckpoint;
    if(videoStartsSinceCheckpoint>=static_cast<std::size_t>(workers)){
      videoStartsSinceCheckpoint=0;
      if(!checkpoint()){ failed=true; return false; }
    }
    ++videoGroups[group].submitted;
    ++videoNext;
    const std::atomic<bool>* cancelPtr = control ? &control->cancel : nullptr;
    activeVideoJobs.push_back(ActiveVideoJob{idx, std::async(std::launch::async,
      [x,idx,this,useGpu,cancelPtr](){
        AnalysisJob j; j.state=x; j.changed=true; j.index=idx;
        VideoFingerprint vf;
        const auto vt0=std::chrono::steady_clock::now();
        // Cooperative cancel (0.9.4.78): Stop aborts the sweep at frame
        // boundaries; control outlives the scan.
        const bool built=videoEngine_.build(x.path,vf,useGpu?&videoGpu_:nullptr,
            &gpuActive_,&j.videoStats,cancelPtr);
        j.buildMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-vt0).count();
        if(built){
          j.state.duration=vf.duration;
          const std::uint64_t h=foldVideoHashes(vf.hashes), mh=foldVideoHashes(vf.mirrorHashes);
          j.state.fingerprint=h; j.state.mirrorFingerprint=mh;
          j.state.crop4x3=vf.crop4x3; j.state.crop1x1=vf.crop1x1; j.state.crop9x16=vf.crop9x16;
          j.state.mirrorCrop4x3=vf.mirrorCrop4x3; j.state.mirrorCrop1x1=vf.mirrorCrop1x1; j.state.mirrorCrop9x16=vf.mirrorCrop9x16;
          j.keptFrames=vf.hashes.size();
          j.ok=!vf.hashes.empty();
        }
        return j;
      })});
    if(!videoWindowOpen){
      videoWindowOpen=true;
      videoWindowT0=std::chrono::steady_clock::now();
    }
    return true;
  };
  auto harvestVideoJob=[&](ActiveVideoJob& av)->bool {
    AnalysisJob j;
    try { j=av.fut.get(); }
    catch(...){
      if(!videoWorkerException) videoWorkerException=std::current_exception();
      failed=true; return false;
    }
    const std::size_t idx=av.index;
    const std::size_t group=idx/static_cast<std::size_t>(workers);
    if(group<videoGroups.size()){
      ++videoGroups[group].done;
      videoGroups[group].maxBuildMs=std::max(videoGroups[group].maxBuildMs,j.buildMs);
    }
    if(telemetryOn && j.ok){
      const std::size_t sampled = j.videoStats.cacheHit ? msf::TelemetryRecorder::kFramesNotProvided : j.videoStats.sampledFrames;
      telemetry_.addVideo(j.state.size, j.state.duration, j.buildMs, j.keptFrames, j.state.path,
                          j.videoStats.decodedFrames, sampled, j.videoStats.cacheHit);
      telemetry_.addVideoGpu(j.videoStats.gpuUsed,j.videoStats.gpuFallback,j.videoStats.gpuMs);
      telemetry_.addVideoPlan(j.videoStats.planDecision,j.videoStats.planReason,
                              j.videoStats.planSparseAccepted,j.videoStats.planSparseRejected,
                              j.videoStats.planSparseSeeks,j.videoStats.planSparseDecoded,
                              j.videoStats.planSparseLandingViolations);
      telemetry_.addVideoStages(j.videoStats.decodeMs,j.videoStats.phashCpuMs);
      telemetry_.addVideoStageSplit(j.videoStats.hwDownloadMs,j.videoStats.swsMs);
      telemetry_.addVideoProfile(j.videoStats.openMs,j.videoStats.derive32Ms,
                                 j.videoStats.fingerprintMs,j.videoStats.selectMs,
                                 j.videoStats.phashWallMs,j.videoStats.cropMs,
                                 j.videoStats.cacheLoadMs,j.videoStats.cacheSaveMs);
      telemetry_.addVideoDecodeErrors(j.videoStats.decodeErrors);
      telemetry_.addVideoNopts(j.videoStats.noptsFrames);
      telemetry_.addVideoHw(j.videoStats.hwUsed, (std::uint64_t)j.videoStats.hwFallbacks);
    }
    if(j.ok && j.videoStats.hwUsed){
      hwFiles_.fetch_add(1);
      std::lock_guard<std::mutex> lk(hwMutex_);
      if(hwBackend_.empty()) hwBackend_=j.videoStats.hwBackend;
      if(!j.videoStats.hwCodec.empty() && hwCodecs_.find(j.videoStats.hwCodec)==std::string::npos){
        if(!hwCodecs_.empty()) hwCodecs_+=",";
        hwCodecs_+=j.videoStats.hwCodec;
      }
    }
    if(j.ok && j.videoStats.hwFallbacks) hwFallbacks_.fetch_add((std::uint64_t)j.videoStats.hwFallbacks);
    // 0.9.4.165 (P1): a build aborted by user cancel is NOT a failure. The
    // admission skeleton stays pending for the next scan; completed frames
    // still persist. Only cancel (not pause) selects the cancelled outcome.
    const bool cancelledNow = control && control->cancel.load(std::memory_order_relaxed);
    const auto persistT0=std::chrono::steady_clock::now();
    if(j.ok){
      FileState vs=j.state; vs.analysisFailed=false;
      if(!db_.upsert(vs)){ failed=true; return false; }
      ++r.analyzed; ++nVidAnalyzed; analyzedCount_.fetch_add(1, std::memory_order_relaxed);
      if(oldByPath.find(vs.path)==oldByPath.end()) ++nAdded; else ++nModified;
      MediaFile mf{vs.path,(MediaKind)vs.kind,vs.size,(std::uint64_t)vs.modified,vs.fingerprint,vs.mirrorFingerprint,vs.crop4x3,vs.crop1x1,vs.crop9x16,vs.mirrorCrop4x3,vs.mirrorCrop1x1,vs.mirrorCrop9x16,vs.duration};
      mf.quickHash=vs.quickHash;
      files_.push_back(mf);
      // 0.9.4.197: persist which successful videos are forced partial
      // fingerprints. Cache hits carry no fresh force flag; leave the stored
      // marker untouched for them. A fresh non-forced build clears any old mark.
      if(!j.videoStats.cacheHit){
        bool markerChanged=false;
        if(j.videoStats.forcedIncomplete) markerChanged=forcedPartialVideos.insert(vs.path).second;
        else markerChanged=forcedPartialVideos.erase(vs.path)>0;
        if(markerChanged) persistForcedPartialVideos();
      }
      if(liveStreamActive) livePipe.addAndMatch(mf,maxDistance,liveEmit);
    } else if(!cancelledNow){
      FileState vf=j.state; vf.fingerprint=0; vf.analysisFailed=true;
      if(!db_.upsert(vf)){ failed=true; return false; }
      ++nFailed;
      r.failedVideoPaths.push_back(j.state.path);
      if(forcedPartialVideos.erase(j.state.path)) persistForcedPartialVideos();
      if(telemetryOn) telemetry_.addFailedFile(true, j.state.path, "decode/analysis failed", j.buildMs);
    }
    // Settlement trace (0.9.4.78) + slow-file log. j.buildMs is the actual
    // worker build time, matching the old rangeFileMs attribution.
    {
      const std::int64_t fms=wallMs();
      const std::string oc=j.ok?"analyzed":(cancelledNow?"cancelled":"failed");
      db_.traceFinish(j.state.path,fms,oc);
      watchdog.noteActivity(steadyMs());
      const std::int64_t admitted=db_.traceAdmitted(j.state.path);
      if(oc=="failed" || (std::int64_t)j.buildMs>=kSlowFileMs)
        slowFileLog("video",j.state.path,admitted,(std::int64_t)(fms-(std::int64_t)j.buildMs),fms,oc);
    }
    if(telemetryOn) telemetry_.addVideoPersistMs(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-persistT0).count());
    ++done;
    if(control&&control->progress) control->progress(done,scanned,j.state.path);
    if(control && control->cancel.load(std::memory_order_relaxed)) cancelled=true;
    if(!failed && done-lastCommitDone>=500){ if(!checkpoint()){ failed=true; return false; } }
    return true;
  };
  auto pumpVideos=[&]()->bool {
    // Harvest every ready result first, then fill freed slots. Completion order
    // and per-file persistence order match the old 5 ms wait_for harvest.
    for(;;){
      bool progressed=false;
      for(std::size_t k=0;k<activeVideoJobs.size();){
        if(activeVideoJobs[k].fut.wait_for(std::chrono::milliseconds(0))==std::future_status::ready){
          ActiveVideoJob av=std::move(activeVideoJobs[k]);
          activeVideoJobs.erase(activeVideoJobs.begin()+static_cast<std::ptrdiff_t>(k));
          if(!harvestVideoJob(av)) return false;
          progressed=true;
          if(cancelled || failed) break;
        } else ++k;
      }
      if(!progressed || cancelled || failed) break;
    }
    while(!failed && !cancelled &&
          videoInputComplete && videoOrderFinalized &&
          !(control && control->pause.load(std::memory_order_relaxed)) &&
          activeVideoJobs.size()<static_cast<std::size_t>(workers) &&
          videoNext<changedVideos.size()){
      const std::size_t group=videoNext/static_cast<std::size_t>(workers);
      if(!prepareVideoGroup(group)) break;
      if(!launchVideoJob(videoNext)) break;
    }
    if(activeVideoJobs.empty() && videoWindowOpen){
      telemetry_.addVideoStageMs(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-videoWindowT0).count());
      videoWindowOpen=false;
    }
    return !failed;
  };
  auto waitOneVideo=[&](){
    if(failed || activeVideoJobs.empty()) return;
    while(!failed && !activeVideoJobs.empty()){
      bool ready=false;
      for(auto& av:activeVideoJobs)
        if(av.fut.wait_for(std::chrono::milliseconds(0))==std::future_status::ready){ ready=true; break; }
      if(ready) break;
      if(checkWatchdog()){ return; }
      activeVideoJobs[0].fut.wait_for(std::chrono::milliseconds(5));
    }
    pumpVideos();
  };
  auto drainVideos=[&](){
    if(failed){
      for(auto& av:activeVideoJobs){ try{ av.fut.wait(); }catch(...){} }
      activeVideoJobs.clear();
      if(videoWindowOpen){
        telemetry_.addVideoStageMs(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-videoWindowT0).count());
        videoWindowOpen=false;
      }
      return;
    }
    while(!failed && !cancelled){
      pumpVideos();
      if(failed) break;
      if(control && control->pause.load(std::memory_order_relaxed)){
        if(stopped(control)) cancelled=true;
        continue;
      }
      if(cancelled) break;
      if(videoNext>=changedVideos.size() && activeVideoJobs.empty()) break;
      if(stopped(control)){ cancelled=true; break; }
      if(activeVideoJobs.empty() && videoNext<changedVideos.size()){
        // A launch failed without setting failed (only pause/cancel can do
        // that); bail out rather than spin.
        pumpVideos();
        if(activeVideoJobs.empty() && videoNext<changedVideos.size()) break;
      } else {
        waitOneVideo();
      }
    }
    // On cancel, in-flight jobs still complete and persist: Stop means "start
    // no new work", not "discard completed work".
    while(!failed && cancelled && !activeVideoJobs.empty()){
      waitOneVideo();
      if(failed) break;
    }
    if(control && control->cancel.load(std::memory_order_relaxed)) cancelled=true;
    if(failed){
      for(auto& av:activeVideoJobs){ try{ av.fut.wait(); }catch(...){} }
      activeVideoJobs.clear();
    }
    if(activeVideoJobs.empty() && videoWindowOpen){
      telemetry_.addVideoStageMs(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-videoWindowT0).count());
      videoWindowOpen=false;
    }
  };
   auto processOne=[&](FileState&& x){
   if(hasIgnored && control->ignoredPaths.find(x.path)!=control->ignoredPaths.end()){ seen.insert(x.path); return; }
   const bool isVid=(kindOf(x.path)==MediaKind::Video);
   if(control && ((isVid && !control->scanVideos) || (!isVid && !control->scanImages))){ seen.insert(x.path); return; }
    ++scanned;
    if(isVid) ++nVidScanned; else ++nImgScanned;
    if(control && control->walked) control->walked(scanned);
    auto it=oldByPath.find(x.path);
   // A skeleton row (fingerprint 0) used to force `changed` unconditionally, which
   // merged two different situations: analysis never completed (cancel/crash, must
   // retry) and analysis completed and failed (deterministic for this content, must
   // NOT be retried or it reports `modified` forever). The explicit
   // analysisFailed flag separates them, so the report converges.
   const bool pendingAnalysis=(it!=oldByPath.end() && it->second.fingerprint==0 && !it->second.analysisFailed);
   // 0.9.4.201: recovery scan re-queues known analysis failures explicitly.
   const bool retryFailed=(recoverBroken && it!=oldByPath.end() && it->second.analysisFailed);
   // 0.9.4.134 fast-rescan: with fastRescan the walk deliberately skipped the
   // 64 KiB read for (size,mtime)-matching rows, so the quick-hash term is not
   // compared (empty would otherwise read as "changed" for every file). Strict
   // mode keeps the 3-way comparison unchanged.
   const bool changed=(it==oldByPath.end()||it->second.size!=x.size||it->second.modified!=x.modified
     ||(!fastRescan && it->second.quickHash!=x.quickHash)||pendingAnalysis||retryFailed||(isVid&&videoRegrid));
  if(!changed){
   // A known analysis failure on identical content is not "changed": there is
   // nothing to redo. It stays out of added/modified and out of the search set.
   ++nUnchanged; unchangedCount_.fetch_add(1, std::memory_order_relaxed); seen.insert(x.path);
   // 0.9.4.201: report remaining failures to the caller (by kind) so the GUI
   // can recommend recovery without requiring detailed-log telemetry.
   if(it!=oldByPath.end() && it->second.analysisFailed){
     if(isVid) r.failedVideoPaths.push_back(x.path); else r.failedImagePaths.push_back(x.path);
   }
   return;
  }
  // added/modified are counted at analysis OUTCOME, not at intent. Counting them
  // here reported a file as successfully indexed before any fingerprint existed.
  // Remove the previous record before re-analysis. If decoding/analysis fails,
  // the stale fingerprint must not silently survive this successful scan.
  if(it!=oldByPath.end()){
    if(!db_.remove(x.path)){ failed=true; return; }
    // Re-analysis is about to decide the new state; clear the old forced mark
    // now and re-add it only if the fresh build is forced partial again.
    if(forcedPartialVideos.erase(x.path)) persistForcedPartialVideos();
  }
  // Skeleton row first: the file list survives interruption (cancel/crash)
  // even before this file is analyzed. Unanalyzed rows carry fingerprint 0,
  // are invisible to matching, and are picked up by the pendingAnalysis rule
  // above. The analysisFailed flag is set only once a failure is observed.
  { FileState sk=x; sk.kind=(int)kindOf(x.path); sk.fingerprint=0; sk.mirrorFingerprint=0; sk.crop4x3=sk.crop1x1=sk.crop9x16=0; sk.mirrorCrop4x3=sk.mirrorCrop1x1=sk.mirrorCrop9x16=0; sk.duration=0; sk.analysisFailed=false;
    if(!db_.upsert(sk)){ failed=true; return; }
    // Admission trace (0.9.4.78): the row above is the crash-frontier
    // anchor; this stamps WHEN it was admitted. Same transaction, so the
    // skeleton and its timestamp commit and roll back together.
    if(!db_.traceAdmit(x.path,wallMs())){ failed=true; return; } }
  seen.insert(x.path);
  changedPaths.insert(x.path);
  if(control&&control->onChangedFile) control->onChangedFile(x.path); // 0.9.4.143
  currentByPath.emplace(x.path,x);
  if(kindOf(x.path)==MediaKind::Image){
   imageBatch.push_back(x.path);
   if(imageBatch.size()>=gpuBatch){ if(!processImageBatch(imageBatch)) failed=true; imageBatch.clear(); }
    } else {
     FileState v=x; v.kind=(int)MediaKind::Video; changedVideos.push_back(std::move(v));
     videoScopeSeen.insert(x.path);
     // 0.9.4.182: hold changed-video metadata until walk input completes so
     // the rolling window can dispatch largest-first (LPT). Skeleton rows and
     // admission traces stay committed at the old worker-group cadence so a
     // crash preserves the admitted frontier.
     if(changedVideos.size()%static_cast<std::size_t>(workers)==0){
       if(!checkpoint()){ failed=true; return; }
     }
   }
   if(!failed && scanned-lastCommitScanned>=1000){ if(!checkpoint()) failed=true; }
  };
  // The walker streams walked files while this thread analyzes them, so CPU/GPU
  // work overlaps the directory walk instead of waiting for it.
  if (!cancelRequested()) telemetry_.setPhase("walk");
  wdPhase="walk";
  walkRead=0;
  std::thread walker([&]{
  try{
  // Deterministic regression seam: prove a walker-thread exception is joined
  // and reported through ScanWorker::failed instead of std::terminate.
  if(std::getenv("MSF_TEST_THROW_WALKER"))
    throw std::runtime_error("MSF_TEST_THROW_WALKER");
  Scanner s; Scanner::ScanCallbacks cb;
  if(control){
   cb.onProgress=[control](std::size_t n){ if(control->listing) control->listing(n); };
   cb.cancel=&control->cancel; cb.pause=&control->pause;
  }
   cb.shouldStop=[&]{ return walkAbort.load(std::memory_order_relaxed); };
   // 0.9.4.134 fast-rescan: skip the 64 KiB read only when the stored row is
   // trusted as-is. Files that will be (re)analyzed anyway -- new rows, pending
   // analysis, stat mismatch, video regrid -- must still hash: their fresh row
   // needs the hash for the identity badge and the fingerprint-cache key.
   if(control && control->fastRescan){
    cb.skipQuickHash=[&](const FileState& f)->bool{
     const auto it=oldByPath.find(f.path);
     if(it==oldByPath.end()) return false;
     const FileState& r=it->second;
     if((std::uint64_t)r.size!=f.size || (std::int64_t)r.modified!=(std::int64_t)f.modified) return false;
     if(r.fingerprint==0 && !r.analysisFailed) return false; // pendingAnalysis retries
     if(recoverBroken && r.analysisFailed) return false; // recovery retry needs fresh quick hash
     if(kindOf(f.path)==MediaKind::Video && videoRegrid) return false;
     return true;
    };
   }
   cb.onFile=[&](FileState&& f){
    // D3-Minimal: bounded push with cancel-aware backpressure. A dropped
    // file (cancel/shutdown) was never analyzed, so the next scan sees it
    // as new ??identical to an unwalked file on cancel.
    const bool isVideo=kindOf(f.path)==MediaKind::Video;
    const bool inScope=!control || (isVideo ? control->scanVideos : control->scanImages);
    const bool ignored=hasIgnored && control->ignoredPaths.find(f.path)!=control->ignoredPaths.end();
    bool waited=false;
    const auto pr=queue.push(std::move(f), control?&control->cancel:nullptr, &waited);
    if(waited) telemetry_.noteWalkerBlocked();
    if(pr==WalkerQueue::PushResult::Pushed){
      telemetry_.recordWalkerEnqueue(queue.size());
      // The visible read-complete count is producer-side: quick-hashed and
      // admitted to the bounded queue. Analysis may block the consumer for a
      // whole image/video batch, so counting only in processOne made this
      // counter freeze while disk reads were still progressing.
      if(inScope && !ignored && control && control->readProgress)
        control->readProgress(++walkRead);
    } else if(pr==WalkerQueue::PushResult::Shutdown) {
      walkAbort.store(true, std::memory_order_relaxed);
    }
   };
   s.scan_stream(root, excl, cb);
   if(control && control->readProgress) control->readProgress(walkRead);
  }catch(...){ walkError.store(true); }
   walkDone.store(true); queue.shutdown();
  });
   std::exception_ptr consumerException;
   try{
   // Stall watchdog (0.9.4.78) rides the consumer idle poll: completions keep
   // resetting it inside batch/range harvests, so a fire here means the whole
   // consumer side (including the current unit) made zero progress.
   while(!failed && !cancelled){
   if(checkWatchdog()) break;
   if(walkDone.load(std::memory_order_relaxed) && queue.empty()){
     if(!videoInputComplete){ videoInputComplete=true; finalizeVideoOrder();
       // The metadata pre-scan + isolated probes are real progress; keep the
       // watchdog from misreading them as a stalled consumer.
       watchdog.noteActivity(steadyMs()); }
   }
   pumpVideos();
   if(failed || cancelled) break;
   FileState x; bool have=false;
   {
    // D1b: a timeout with an empty queue while the walker is alive is a
    // genuine consumer-idle poll (starved tick). While video jobs are in
    // flight, poll at the old 5 ms harvest cadence so freed slots fill fast.
    // Spurious wakeups and the drained exit are not counted.
    const int waitMs = activeVideoJobs.empty() ? 50 : 5;
    const bool dataReady = queue.waitForData(waitMs);
    if(queue.tryPop(x)){ telemetry_.recordWalkerDequeue(queue.size()); have=true; }
    else if(!dataReady && !walkDone.load()) telemetry_.noteWalkerStarved(); }
   if(have) processOne(std::move(x));
   pumpVideos();
   if(stopped(control)) cancelled=true;
   else if(walkDone.load() && queue.empty() && activeVideoJobs.empty() &&
           videoNext>=changedVideos.size()){
     if(!telemetryWalkTimed){ telemetryWalkTimed=true; telemetry_.addWalkMs(telemetryMsSince()); }
     walkCompleted=true; break;
   }
  }
  }catch(...){
    consumerException=std::current_exception();
    failed=true;
  }
   if(failed || cancelled || walkError.load() || consumerException)
     walkAbort.store(true, std::memory_order_relaxed);
   queue.shutdown();
   if(walker.joinable()) walker.join();
   if(consumerException){
     if(tx) db_.rollbackTransaction();
     std::rethrow_exception(consumerException);
   }
   if(videoWorkerException){
     if(tx) db_.rollbackTransaction();
     std::rethrow_exception(videoWorkerException);
   }
   if(walkError.load()){
     if(tx) db_.rollbackTransaction();
     throw std::runtime_error("directory walker failed; see backend log");
   }
  if(!failed && !cancelled && !imageBatch.empty()){ if(!processImageBatch(imageBatch)) failed=true; imageBatch.clear(); }
   // Drain-on-cancel: Stop means "read no new files", not "discard work already
   // read". Admitted-but-unanalyzed images (bounded batch, seconds of work)
   // complete analysis so their fingerprints index; otherwise a stop after
   // hours of reading would keep zero index. Videos follow the same
   // preservation rule with the rolling pool: active jobs join and persist,
   // no new jobs start after cancel; only the bounded in-flight set is drained
   // (unbounded new work would stall Stop for minutes). A DB error while
   // draining still marks failure.
  if(!failed && cancelled && !imageBatch.empty()){
    if(!processImageBatch(imageBatch)) failed=true;
    imageBatch.clear();
  }
   if(!videoOrderFinalized){ videoInputComplete=true; finalizeVideoOrder(); watchdog.noteActivity(steadyMs()); }
   drainVideos();
   if(!failed){
     // D1b/D2: record worker-sized submission groups whose jobs all settled.
     // Same range semantic as the old wave (count + slowest file); cancelled
     // partial groups are included, failed scans stay absent.
     for(const auto& g : videoGroups)
       if(g.submitted>0 && g.done==g.submitted)
         telemetry_.recordVideoRange(g.submitted,g.maxBuildMs);
   }
   if(failed){ if(tx) db_.rollbackTransaction(); r.scanned=scanned; r.added=nAdded; r.modified=nModified; r.unchanged=nUnchanged; r.failed=nFailed; r.imgScanned=nImgScanned; r.vidScanned=nVidScanned; r.imgAnalyzed=nImgAnalyzed; r.vidAnalyzed=nVidAnalyzed; r.imgPairs=nImgPairs; r.vidPairs=nVidPairs; r.completed=false; return finishScan(ScanTerminal::Failed); }
 // Deleted detection needs the complete seen set: only on fully walked scans.
 // Previously indexed files that no longer exist are removed then. Ignored rows
 // are retained in the database (they reappear only when unignored and rescanned).
 // 0.9.4.116: the removal now also drops the match pairs and thumbnails
 // (forgetRows inside the scan's own transaction). The old remove() deleted
 // only the files row, so a deleted file survived as a phantom group member
 // (0-byte size, blank detail) with its pair rows intact forever.
 if(walkCompleted){
  std::vector<std::string> removedPaths;
  for(auto& o:old){ if(seen.find(o.path)!=seen.end()) continue; if(hasIgnored && control->ignoredPaths.find(o.path)!=control->ignoredPaths.end()) continue; removedPaths.push_back(o.path); ++nRemoved; }
  if(!removedPaths.empty()){
    if(!db_.forgetNoTransaction(removedPaths)) failed=true;
    bool markerChanged=false;
    for(const auto& rp:removedPaths) if(forcedPartialVideos.erase(rp)) markerChanged=true;
    if(markerChanged) persistForcedPartialVideos();
  }
 }
   if(failed){ if(tx) db_.rollbackTransaction(); r.scanned=scanned; r.added=nAdded; r.modified=nModified; r.unchanged=nUnchanged; r.failed=nFailed; r.imgScanned=nImgScanned; r.vidScanned=nVidScanned; r.imgAnalyzed=nImgAnalyzed; r.vidAnalyzed=nVidAnalyzed; r.imgPairs=nImgPairs; r.vidPairs=nVidPairs; r.completed=false; return finishScan(ScanTerminal::Failed); }
 // Persist everything done so far, including on cancel: partial progress is
 // kept by design (checkpoints), so interruption never loses the file list.
  if(!checkpoint()){ r.completed=false; return finishScan(ScanTerminal::Failed); }
 r.scanned=scanned; r.added=nAdded; r.modified=nModified; r.unchanged=nUnchanged; r.failed=nFailed; r.imgScanned=nImgScanned; r.vidScanned=nVidScanned; r.imgAnalyzed=nImgAnalyzed; r.vidAnalyzed=nVidAnalyzed; r.imgPairs=nImgPairs; r.vidPairs=nVidPairs;
 r.removed=nRemoved;
 if(cancelled||(control&&control->cancel.load())) r.completed=false;
 // Final commit also closes the trailing transaction checkpoint() reopened:
 // leaving it open would make the *next* scan's BEGIN fail and return empty.
  if(tx && !db_.commitTransaction()){ db_.rollbackTransaction(); r.completed=false; return finishScan(ScanTerminal::Failed); }
 candidateStates_=db_.all(); rebuildCandidateIndexes();
 // Unchanged files must participate in every incremental search.
  files_.clear();
  const auto currentStates=db_.all(); files_.reserve(currentStates.size());
  for(const auto& x:currentStates) if(x.fingerprint){
   if(hasIgnored && control->ignoredPaths.find(x.path)!=control->ignoredPaths.end()) continue;
   const bool video=kindOf(x.path)==MediaKind::Video;
   if(control && ((video&&!control->scanVideos)||(!video&&!control->scanImages))) continue;
   files_.push_back({x.path,(MediaKind)x.kind,x.size,(std::uint64_t)x.modified,x.fingerprint,x.mirrorFingerprint,x.crop4x3,x.crop1x1,x.crop9x16,x.mirrorCrop4x3,x.mirrorCrop1x1,x.mirrorCrop9x16,x.duration});
   files_.back().quickHash=x.quickHash; // 0.9.4.106: content-identity badge input
   if(video){ loadVideoAnchors(videoEngine_, files_.back()); ++r.indexedVideos; }
  }
  ScanPipeline pipe; pipe.setSharedTemporalEngine(&videoEngine_); pipe.setVideoGpuBackend(&videoGpu_); pipe.setVideoGpuActivity(&gpuActive_); for(auto&f:files_)pipe.add(f);
  // 0.9.4.81 mode-aware final pass. Sequential (B) keeps the full pass (null
  // filter). Live (A) restricts it to pairs touching a file changed this scan.
  // Hybrid (A+B) additionally skips image pairs where BOTH sides changed, on the
  // guarantee that the live streaming pass already emitted them -- guarded by
  // liveMatch, because with no streaming consumer (e.g. CLI) the live index was
  // never built and every pair must still be verified here.
  std::vector<char> changedFiles;
  const std::vector<char>* changedPtr=nullptr;
  if(analyzeMode!=AnalyzeMode::Sequential){
    changedFiles.assign(files_.size(),0);
    for(std::size_t i=0;i<files_.size();++i)
      if(changedPaths.find(files_[i].path)!=changedPaths.end()) changedFiles[i]=1;
    changedPtr=&changedFiles;
  }
  if(baselineFullPass){
    // 0.9.4.130: no completeness baseline for this engine -> verify every pair
    // once regardless of changed state (see the declaration near liveEmit),
    // then stamp it after the completed pass. This heals an index whose stored
    // set was written by the buggy live pass, without re-fingerprinting a
    // single file: candidates come from the existing index.
    changedPtr=nullptr;
    msf::backendLogLine(std::string("matchBaseline=forceFullPass engine=")+kEngineVersion+
                        " stored="+(baselineVersion.empty()?std::string("missing"):baselineVersion)+
                        ((control && control->forceFullPass) ? std::string(" dirty=1") : std::string()));
  }
  const bool skipBothChangedImages=(analyzeMode==AnalyzeMode::Hybrid)&&liveMatch;
  // 0.9.4.81 B-slice: Sequential processes the image pass in 1000-file windows
  // with a resume frontier. The frontier is keyed by engine version, max
  // distance and a hash of the current file set, so it is honored only when the
  // SAME files are re-scanned after an interrupted run; it is cleared when the
  // pass completes, so a normal rescan still does the full pass. A/AB keep the
  // unsliced final pass (their filter already bounds the work).
  constexpr std::size_t kAnalyzeSliceFiles=1000;
  const std::size_t sliceGroups=(analyzeMode==AnalyzeMode::Sequential)?kAnalyzeSliceFiles:0;
  std::size_t startImageGroups=0;
  std::string frontierKey;
  if(analyzeMode==AnalyzeMode::Sequential){
    std::uint64_t h=1469598103934665603ULL; // FNV-1a
    auto mix=[&](std::uint64_t v){ h^=v; h*=1099511628211ULL; };
    for(const auto& f:files_){
      for(unsigned char ch: f.path) mix(ch);
      mix(0x1ULL); mix(f.size); mix((std::uint64_t)f.modified); mix(f.fingerprint); mix((std::uint64_t)f.kind);
    }
    std::ostringstream k; k<<kEngineVersion<<"|"<<maxDistance<<"|"<<files_.size()<<"|"<<std::hex<<h;
    frontierKey=k.str();
    const std::string fr=db_.analyzeFrontier();
    const std::string pre=frontierKey+"#";
    if(fr.rfind(pre,0)==0){
      try{ startImageGroups=(std::size_t)std::stoull(fr.substr(pre.size())); }catch(...){ startImageGroups=0; }
    }
    if(startImageGroups>0)
      msf::backendLogLine(std::string("analyzeResume fromGroups=")+std::to_string(startImageGroups));
  }
  std::function<void(int,std::size_t,std::size_t)> onSlice;
  const std::function<void(int,std::size_t,std::size_t)>* onSlicePtr=nullptr;
  if(analyzeMode==AnalyzeMode::Sequential){
    onSlice=[&](int phase,std::size_t done,std::size_t totalG){
      msf::backendLogLine(std::string("analyzeSlice phase=")+std::to_string(phase)+" "+
                          std::to_string(done)+"/"+std::to_string(totalG));
      // Persist the accumulated match set FIRST, then advance the frontier: a
      // crash between the two re-verifies this slice (safe) rather than skipping
      // an unpersisted one (unsafe). Only the image-full phase (0) drives the
      // resume frontier; video/crop windows just checkpoint.
      if(control && control->analyzeCheckpoint) control->analyzeCheckpoint();
      if(phase==0){ std::ostringstream v; v<<frontierKey<<"#"<<done; db_.setAnalyzeFrontier(v.str()); }
    };
    onSlicePtr=&onSlice;
  }
  // The final analyze pass can grind through millions of candidate pairs (plus
  // a video re-decode per video pair). Without a stop check, cancel/pause
  // during this phase did nothing until it finished ??the force-quit path
  // that lost every streamed match. Poll pause-aware, like stopped().
  auto stopCheck=[&]()->bool{
   if(!control) return false;
   while(control->pause.load()&&!control->cancel.load()) std::this_thread::sleep_for(std::chrono::milliseconds(80));
   // Watchdog tick (0.9.4.78): the analyze loops poll here, so a tick proves
   // the loop is alive. Checked BEFORE stamping activity so a hung pair (no
   // more polls) trips the silence detector. Diagnose-only during analyze
   // (unit kind "analyze" never cancels).
   checkWatchdog();
   watchdog.noteActivity(steadyMs());
   return control->cancel.load();
  };
  ScanStats st;
  const auto benchAT0=std::chrono::steady_clock::now();
  // Cluster count for telemetry: the path-keyed union-find declared before the
  // walk, fed by the live pass (Hybrid's both-changed image pairs) and this
  // final pass (every other emitted pair) -- the same two streams, merged the
  // same way, that the GUI's own union-find consumes. ScanStats.groups counts
  // pairs (pinned by pipeline tests and the CLI journal), so telemetry's
  // matches.groups carries the cluster count shown beside "pairs" instead.
  if (!cancelRequested()) telemetry_.setPhase("analyze");
  wdPhase="analyze";
  beginWdUnit("analyze",{},files_.size());
  st=pipe.analyze(maxDistance,[&](const MediaMatch& m){
   watchdog.noteActivity(steadyMs());
   if(telemetryOn) telemetry_.addStreamedMatch();
   if (m.left < files_.size() && m.right < files_.size()) {
     // Pairs are kind-homogeneous (image and video indexes are separate), so
     // the left side determines the pair's kind. If a mixed pair ever appears
     // it is counted for neither kind rather than misattributed.
     const bool lVid = files_[m.left].kind == MediaKind::Video;
     const bool rVid = files_[m.right].kind == MediaKind::Video;
     if (lVid == rVid) { if (lVid) ++nVidPairs; else ++nImgPairs; }
     tlUnion(files_[m.left].path, files_[m.right].path, lVid);
   }
   SearchMatchRef ref{m.left,m.right,m.percent};
   if(control && control->onMatchRef) control->onMatchRef(ref);
    if(control && control->onMatch) {
      SearchMatch sm{files_[m.left].path,files_[m.right].path,m.percent};
      sm.contentIdentical=m.contentIdentical;
      if(files_[m.left].kind==MediaKind::Video) ++r.videoMatches;
      control->onMatch(sm);
    }
    if(!control || control->retainMatches) {
      if(!control || control->maxRetainedMatches==0 || r.matches.size()<control->maxRetainedMatches) {
        SearchMatch sm{files_[m.left].path,files_[m.right].path,m.percent};
        sm.contentIdentical=m.contentIdentical;
        r.matches.push_back(std::move(sm));
      }
    }
  }, stopCheck, changedPtr, skipBothChangedImages, sliceGroups, onSlicePtr, startImageGroups);
  telemetry_.addAnalyzeMs(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-benchAT0).count());
  // D9a: hand the analyze stage split to the recorder. Copy only -- the
  // pipeline fills a plain struct and no recorder pointer ever travels down
  // into ScanPipeline or the verification code.
  if(telemetryOn) telemetry_.setAnalyzeTelemetry(st.analyze);
  // 0.9.4.81 B-slice: a completed Sequential pass clears the resume frontier so
  // the next identical scan still runs the full pass. An interrupted pass keeps
  // it so the next scan resumes from the last checkpointed slice.
  if(analyzeMode==AnalyzeMode::Sequential && !cancelled && !(control&&control->cancel.load()))
    db_.setAnalyzeFrontier("");
  // A stop during analyze() aborts the pair loops above (partial matches were
  // already streamed via onMatch); mark the report incomplete like every
  // other stop path. analyze() itself never propagates. Only completed scans
  // refresh the last-scan marker (a cancelled run must not claim freshness).
  if(cancelled||(control&&control->cancel.load())) r.completed=false;
  else if(managedIndexActive_) IndexManager::updateLastScan(managedIndex_);
  // 0.9.4.130: a completed pass (Sequential always; A/AB whenever the baseline
  // was current or this scan just ran the one-time full pass) leaves the
  // stored match set complete for this engine, so stamp the completeness
  // baseline. Cancelled or failed scans leave it untouched: the next scan
  // repeats the full pass instead of trusting a partial set. A failed stamp
  // write is meta-only and simply repeats the pass next time -- it must never
  // fail or roll back the already-committed scan results.
  if(!cancelled && !(control&&control->cancel.load()) && !failed)
    db_.setMatchBaseline(kEngineVersion);
   // Sampling-generation stamp (shared completed/cancelled invariant). Video
   // rescan-reuse requires the stamp (videoRegrid forces re-analysis while
   // unstamped). The stamp is written only when this scan actually processed
   // video scope: a scan with scanVideos=false never touches it, even
   // vacuously, and ignored rows never count as evidence (they were not
   // processed, so they must not promote a stale generation to current).
   // Concretely every pre-existing video row must sit in videoScopeSeen,
   // which records only post-ignored, post-scope, actually-admitted videos.
   // Newly discovered videos have no old row and follow normal admission.
   // Unreached legacy rows keep the next scan on regrid by holding the old
   // value, so unignoring them later re-analyzes instead of reusing stale
   // fingerprints. A failed stamp write keeps the old value (safe regrid)
   // and never fails or rolls back the already-committed scan results.
   {
    bool videoScopeProcessed=true;
    if(control && !control->scanVideos) videoScopeProcessed=false;
    else {
     for(auto& o:old){
      if((MediaKind)o.kind!=MediaKind::Video) continue;
      if(videoScopeSeen.find(o.path)==videoScopeSeen.end()){ videoScopeProcessed=false; break; }
     }
    }
    // The return value is checked, not ignored: on a metadata-write failure the
    // old generation is kept (the failed write changed nothing), so the next
    // video scan safely regrids instead of trusting an unwritten stamp. The
    // failure is metadata-only — the scan results are already committed and
    // valid, so it must not fail or roll back the search.
    if(videoScopeProcessed){ if(!db_.setSamplingGeneration(effectiveSamplingGeneration)){ } }
   }
  // Distinct linkage clusters among this scan's pairs (live + final streams).
  // The GUI rebuilds the same union-find from streamed matches, so telemetry's
  // matches.groups agrees with what the user sees (st.groups counts pairs
  // instead). Per-kind split for the user-facing summary: a cluster never
  // spans kinds because image and video candidate indexes are separate, so
  // counting roots and members per kind partitions the totals exactly.
  {
    std::unordered_set<std::string> roots;
    std::unordered_set<std::string> imgRoots, vidRoots;
    std::size_t nImgDup = 0, nVidDup = 0;
    for (const auto& kv : tlParent) {
      const std::string rt = tlFind(kv.first);
      roots.insert(rt);
      const auto kt = tlKind.find(kv.first);
      if (kt != tlKind.end() && kt->second == 'v') {
        vidRoots.insert(rt);
        ++nVidDup;
      } else {
        imgRoots.insert(rt);
        ++nImgDup;
      }
    }
    clusterGroups = roots.size();
    r.imgGroups = imgRoots.size(); r.vidGroups = vidRoots.size();
    r.imgDupFiles = nImgDup; r.vidDupFiles = nVidDup;
  }
  // 0.9.4.129: st.groups counts final-pass pairs; Hybrid's live-owned image
  // pairs are added back so AB reports the same total as A/B for the same
  // dataset (r.groups is a pair count -- pinned by pipeline tests/CLI journal).
  r.candidates=st.candidates;r.groups=st.groups+nLiveImgPairs;r.candidateReductionPercent=st.candidateReductionPercent; r.videoCandidatePairs=st.videoCandidates;r.videoTemporalChecks=st.videoTemporalChecks;
  r.imgScanned=nImgScanned; r.vidScanned=nVidScanned;
  r.imgAnalyzed=nImgAnalyzed; r.vidAnalyzed=nVidAnalyzed;
  r.imgPairs=nImgPairs; r.vidPairs=nVidPairs;
  // Dataset fingerprint runs HERE, after all productive work (walk, analysis,
  // matching), not before it. It exists only for telemetry (S6 dataset
  // identity) and must never gate progress: previously it hashed the entire
  // dataset first, so on huge datasets nothing was indexed for minutes/hours
  // and every early stop left zero progress. Scope-aware as before; skipped
  // entirely when telemetry is off, and skipped on cancel/failure so a stop
  // or an error is reported promptly instead of hashing first. A skipped
  // fingerprint leaves the default not_available state, same as before.
  // cancelRequested() (live flag) is checked rather than only the local
  // `cancelled`, so a Stop landing during analyze also skips the hash.
  if (telemetryOn && walkCompleted && !cancelled && !failed && !cancelRequested()) {
    telemetry_.setPhase("fingerprint");
    wdPhase="fingerprint";
    beginWdUnit("fingerprint",{},0);
    const bool scopeImages = !control || control->scanImages;
    const bool scopeVideos = !control || control->scanVideos;
    // 0.9.4.86: the fingerprint re-reads every in-scope file (full SHA-256).
    // Measured at 1388-1437 s / 68.9 GB for 177,160 files (~65-68 % of wall
    // time) on a full rescan, yet it feeds only the telemetry JSON's dataset
    // identity, never the results. Build a cheap file-set key from the index
    // rows -- the same (path,size,modified,quickHash) triple the walk uses to
    // detect change -- and reuse the stored fingerprint when it is unchanged,
    // so a rescan of an unchanged dataset skips the re-read entirely.
    std::string key = std::string("fpv=")+std::to_string(msf::kDatasetFingerprintVersion)+
                      ";scope="+(scopeImages?"i":"")+(scopeVideos?"v":"")+"\n";
    {
      auto rows = db_.all();
      std::sort(rows.begin(), rows.end(), [](const FileState&a,const FileState&b){ return a.path<b.path; });
      key.reserve(key.size() + rows.size()*80);
      for (const auto& x : rows) {
        const bool video = kindOf(x.path)==MediaKind::Video;
        if (video && !scopeVideos) continue;
        if (!video && !scopeImages) continue;
        key += x.path; key += ';'; key += std::to_string(x.size); key += ';';
        key += std::to_string(x.modified); key += ';'; key += x.quickHash; key += '\n';
      }
    }
    const std::string keyHash = msf::sha256Hex(reinterpret_cast<const unsigned char*>(key.data()), key.size());
    msf::DatasetFingerprint fp;
    bool cacheHit = false;
    {
      const std::string cached = db_.datasetFingerprintCache();
      const std::size_t p1 = cached.find('|');
      if (p1 != std::string::npos && cached.compare(0, p1, keyHash) == 0) {
        const std::size_t p2 = cached.find('|', p1+1);
        const std::size_t p3 = (p2==std::string::npos)?std::string::npos:cached.find('|', p2+1);
        if (p2 != std::string::npos && p3 != std::string::npos) {
          try {
            fp.state = "measured";
            fp.fingerprint = cached.substr(p1+1, p2-p1-1);
            fp.fileCount = std::stoull(cached.substr(p2+1, p3-p2-1));
            fp.totalBytes = std::stoull(cached.substr(p3+1));
            cacheHit = !fp.fingerprint.empty();
          } catch (...) { cacheHit = false; }
        }
      }
    }
    if (cacheHit) {
      msf::backendLogLine(std::string("datasetFingerprint cache=hit files=")+std::to_string(fp.fileCount)+" bytes="+std::to_string(fp.totalBytes));
    } else {
      // 0.9.4.89: incremental hashing. The DB's content_hash table lets the
      // fingerprint re-read only changed/new files; unchanged files reuse their
      // stored SHA-256. This turns a "few files changed" rescan from a full
      // 68 GB re-read (measured ~25 min) into seconds.
      msf::DatasetHashCache hcache;
      hcache.get = [this](const std::string& rel, std::uint64_t size, std::int64_t mod, std::string& h) {
        return db_.contentHashGet(rel, size, mod, h);
      };
      hcache.put = [this](const std::string& rel, std::uint64_t size, std::int64_t mod, const std::string& h) {
        db_.contentHashPut(rel, size, mod, h);
      };
      fp = msf::computeDatasetFingerprint(
          root, control ? &control->cancel : nullptr,
          control && control->fingerprintProgress
              ? [&](std::size_t n, std::uint64_t b, const std::string& p) {
                  watchdog.noteActivity(steadyMs());
                  control->fingerprintProgress(n, b, p);
                }
              : std::function<void(std::size_t,std::uint64_t,const std::string&)>(),
          scopeImages, scopeVideos, hcache);
      msf::backendLogLine(std::string("datasetFingerprint cache=miss state=")+fp.state+
                          " files="+std::to_string(fp.fileCount)+" bytes="+std::to_string(fp.totalBytes)+
                          " cached="+std::to_string(fp.cachedFiles));
      if (fp.state == "measured")
        db_.setDatasetFingerprintCache(keyHash + "|" + fp.fingerprint + "|" +
                                       std::to_string(fp.fileCount) + "|" + std::to_string(fp.totalBytes));
    }
    telemetry_.setDatasetFingerprint(fp);
  }
  // The only incomplete arrival here is cancellation (all failure paths
  // returned early with Failed above), so incomplete means Cancelled.
  return finishScan(r.completed ? ScanTerminal::Completed : ScanTerminal::Cancelled);
}
}


