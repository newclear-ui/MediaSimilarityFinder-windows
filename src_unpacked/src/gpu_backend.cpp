#include "gpu_backend.h"
#include <algorithm>
#include <utility>
#ifdef MSF_HAS_CUDA
#include <cuda_runtime_api.h>
extern "C" void* msf_cuda_backend_create();
extern "C" void msf_cuda_backend_destroy(void*);
extern "C" bool msf_cuda_backend_hash_batch(void*,const std::uint8_t*,std::uint64_t,std::uint64_t*);
extern "C" bool msf_cuda_backend_hash_pair_batch(void*,const std::uint8_t*,std::uint64_t,std::uint64_t*,std::uint64_t*);
// D4a: plain POD out-param so no CUDA type crosses the abstraction boundary.
struct CudaBackendHashTiming {
    int measured;
    double h2dDeviceMs, kernelDeviceMs, d2hDeviceMs;
    double syncHostMs, hostTotalMs;
};
extern "C" void msf_cuda_backend_hash_timing(void*,CudaBackendHashTiming*);
extern "C" bool msf_cuda_backend_ssim_batch(void*,const std::uint8_t*,const std::uint8_t*,std::uint64_t,double*);
extern "C" bool msf_cuda_backend_ssim_pair_batch(void*,const std::uint8_t*,const std::uint8_t*,std::uint64_t,double*);
#endif

namespace msf {
struct GpuBackend::Impl {
#ifdef MSF_HAS_CUDA
    void* cuda=nullptr;
#endif
};

GpuBackend::GpuBackend() : impl_(new Impl{}) {
#ifdef MSF_HAS_CUDA
    impl_->cuda=msf_cuda_backend_create();
#endif
}
GpuBackend::~GpuBackend() {
#ifdef MSF_HAS_CUDA
    if(impl_) msf_cuda_backend_destroy(impl_->cuda);
#endif
    delete impl_;
}
GpuBackend::GpuBackend(GpuBackend&& o) noexcept : impl_(std::exchange(o.impl_,nullptr)), kind_(o.kind_) {}
GpuBackend& GpuBackend::operator=(GpuBackend&& o) noexcept {
    if(this==&o) return *this;
#ifdef MSF_HAS_CUDA
    if(impl_) msf_cuda_backend_destroy(impl_->cuda);
#endif
    delete impl_; impl_=std::exchange(o.impl_,nullptr); kind_=o.kind_; return *this;
}

GpuInfo GpuBackend::detect() const {
#ifdef MSF_HAS_CUDA
    int n=0;
    if(cudaGetDeviceCount(&n)!=cudaSuccess || n<=0) return {};
    cudaDeviceProp prop{};
    if(cudaGetDeviceProperties(&prop,0)!=cudaSuccess) return {};
    std::size_t freeBytes=0,totalBytes=0;
    if(cudaMemGetInfo(&freeBytes,&totalBytes)!=cudaSuccess) totalBytes=static_cast<std::size_t>(prop.totalGlobalMem);
    return {true,prop.name,prop.major,prop.minor,static_cast<std::size_t>(prop.totalGlobalMem),freeBytes};
#else
    return {};
#endif
}
bool GpuBackend::available() const {
    if(kind_==GpuBackendKind::Cpu) return false;
#ifdef MSF_HAS_CUDA
    return impl_ && impl_->cuda && detect().available;
#else
    return false;
#endif
}
std::string GpuBackend::driverVersion() const {
#ifdef MSF_HAS_CUDA
    int version=0;if(cudaDriverGetVersion(&version)!=cudaSuccess||version<=0)return {};return std::to_string(version);
#else
    return {};
#endif
}
std::string GpuBackend::backendName() const {    // Canonical resolved name: what actually executes, not what was asked.
    if(kind_==GpuBackendKind::Cpu) return "CPU";
#ifdef MSF_HAS_CUDA
    if(kind_==GpuBackendKind::Cuda) return detect().available ? "CUDA" : "CPU";
    return detect().available ? "CUDA" : "CPU";
#else
    return "CPU";
#endif
}
double GpuBackend::computeUnits() const {
#ifdef MSF_HAS_CUDA
    int n = 0;
    if (cudaGetDeviceCount(&n) != cudaSuccess || n <= 0) return 0.0;
    cudaDeviceProp prop{};
    if (cudaGetDeviceProperties(&prop, 0) != cudaSuccess) return 0.0;
    return prop.multiProcessorCount > 0 ? (double)prop.multiProcessorCount : 0.0;
#else
    return 0.0;
#endif
}
std::size_t GpuBackend::recommendedBatchSize(std::size_t requested) const {    requested=std::max<std::size_t>(1,requested);
    const auto info=detect();
    if(!info.available || info.freeMemoryBytes==0) return 0;
    constexpr std::size_t bytesPerImage = GpuBackend::kTransferBytesPerUnit;
    const std::size_t budget=info.freeMemoryBytes/2;
    const std::size_t byMemory=std::max<std::size_t>(1,budget/bytesPerImage);
    return std::min(requested,byMemory);
}
bool GpuBackend::hashBatch(const std::uint8_t* g,std::uint64_t n,std::uint64_t* out,HashTiming* timing) const {
    std::lock_guard<std::mutex> lock(hashMutex_);
    if(timing) *timing=HashTiming{};
    if(!g||!out||n==0||!available()) return false;
#ifdef MSF_HAS_CUDA
    if(!msf_cuda_backend_hash_batch(impl_->cuda,g,n,out)) return false;
    if(timing){
        CudaBackendHashTiming t{};
        msf_cuda_backend_hash_timing(impl_->cuda,&t);
        if(t.measured){
            timing->measured=true;
            timing->h2dDeviceMs=t.h2dDeviceMs;
            timing->kernelDeviceMs=t.kernelDeviceMs;
            timing->d2hDeviceMs=t.d2hDeviceMs;
            timing->syncHostMs=t.syncHostMs;
            timing->hostTotalMs=t.hostTotalMs;
        }
    }
    return true;
#else
    return false;
#endif
}
bool GpuBackend::hashBatchPair(const std::uint8_t* g,std::uint64_t n,
                               std::uint64_t* normalOut,std::uint64_t* mirrorOut,
                               HashTiming* timing) const {
    std::lock_guard<std::mutex> lock(hashMutex_);
    if(timing) *timing=HashTiming{};
    if(!g||!normalOut||!mirrorOut||n==0||!available()) return false;
#ifdef MSF_HAS_CUDA
    if(!msf_cuda_backend_hash_pair_batch(impl_->cuda,g,n,normalOut,mirrorOut)) return false;
    if(timing){
        CudaBackendHashTiming t{};
        msf_cuda_backend_hash_timing(impl_->cuda,&t);
        if(t.measured){
            timing->measured=true;
            timing->h2dDeviceMs=t.h2dDeviceMs;
            timing->kernelDeviceMs=t.kernelDeviceMs;
            timing->d2hDeviceMs=t.d2hDeviceMs;
            timing->syncHostMs=t.syncHostMs;
            timing->hostTotalMs=t.hostTotalMs;
        }
    }
    return true;
#else
    return false;
#endif
}
bool GpuBackend::ssimBatch(const std::uint8_t* a,const std::uint8_t* b,std::uint64_t n,double* out) const {
    std::lock_guard<std::mutex> lock(hashMutex_);
    if(!a||!b||!out||n==0||!available()) return false;
#ifdef MSF_HAS_CUDA
    return msf_cuda_backend_ssim_batch(impl_->cuda,a,b,n,out);
#else
    return false;
#endif
}
bool GpuBackend::ssimBatchPair(const std::uint8_t* a,const std::uint8_t* b,std::uint64_t n,double* out) const {
    std::lock_guard<std::mutex> lock(hashMutex_);
    if(!a||!b||!out||n==0||!available()) return false;
#ifdef MSF_HAS_CUDA
    return msf_cuda_backend_ssim_pair_batch(impl_->cuda,a,b,n,out);
#else
    return false;
#endif
}
}
