#pragma once
// 0.9.4.200: Modern internal line-icon set (Classic keeps its original glyphs
// and emoji text). Header-only, QPainter-drawn at 24x24 logical units so no
// extra Qt module/plugin or resource file is required and every icon is
// recolored for its state (normal / ON / destructive).
#include <QColor>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

namespace msf::icons {

enum class Kind {
    Play,
    Pause,
    Stop,
    Eye,
    FolderOpen,
    ShieldCheck,
    FileText,
    Flask,
    Sliders,
    HelpCircle,
    Grid,
    List
};

inline void draw(QPainter& p, Kind kind, const QColor& color) {
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(color);
    pen.setWidthF(1.9);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    auto fillPath = [&](const QPainterPath& path) {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawPath(path);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
    };
    auto fillEllipse = [&](const QPointF& c, qreal rx, qreal ry) {
        p.save();
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(c, rx, ry);
        p.restore();
    };

    switch (kind) {
    case Kind::Play: {
        QPainterPath path;
        path.moveTo(8.2, 5.4);
        path.lineTo(18.6, 12.0);
        path.lineTo(8.2, 18.6);
        path.closeSubpath();
        fillPath(path);
        break;
    }
    case Kind::Pause:
        p.save();
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(6.8, 5.0, 3.6, 14.0), 1.4, 1.4);
        p.drawRoundedRect(QRectF(13.6, 5.0, 3.6, 14.0), 1.4, 1.4);
        p.restore();
        break;
    case Kind::Stop:
        p.save();
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(6.0, 6.0, 12.0, 12.0), 2.4, 2.4);
        p.restore();
        break;
    case Kind::Eye: {
        QPainterPath eye;
        eye.moveTo(2.6, 12.0);
        eye.cubicTo(5.0, 7.4, 8.4, 5.4, 12.0, 5.4);
        eye.cubicTo(15.6, 5.4, 19.0, 7.4, 21.4, 12.0);
        eye.cubicTo(19.0, 16.6, 15.6, 18.6, 12.0, 18.6);
        eye.cubicTo(8.4, 18.6, 5.0, 16.6, 2.6, 12.0);
        eye.closeSubpath();
        p.drawPath(eye);
        p.drawEllipse(QPointF(12.0, 12.0), 3.0, 3.0);
        fillEllipse(QPointF(12.0, 12.0), 1.15, 1.15);
        break;
    }
    case Kind::FolderOpen: {
        QPainterPath tab;
        tab.moveTo(3.2, 8.2);
        tab.lineTo(3.2, 6.2);
        tab.quadTo(3.2, 4.8, 4.6, 4.8);
        tab.lineTo(9.0, 4.8);
        tab.lineTo(11.2, 7.0);
        tab.lineTo(18.8, 7.0);
        tab.quadTo(20.2, 7.0, 20.2, 8.4);
        tab.lineTo(20.2, 9.6);
        p.drawPath(tab);
        QPainterPath flap;
        flap.moveTo(3.4, 9.6);
        flap.lineTo(20.0, 9.6);
        flap.quadTo(21.2, 9.6, 20.8, 10.8);
        flap.lineTo(19.3, 18.2);
        flap.quadTo(19.0, 19.6, 17.6, 19.6);
        flap.lineTo(5.7, 19.6);
        flap.quadTo(4.4, 19.6, 4.0, 18.3);
        flap.closeSubpath();
        p.drawPath(flap);
        break;
    }
    case Kind::ShieldCheck: {
        QPainterPath shield;
        shield.moveTo(12.0, 3.0);
        shield.lineTo(19.0, 5.8);
        shield.lineTo(19.0, 11.2);
        shield.cubicTo(19.0, 15.5, 16.1, 19.0, 12.0, 21.0);
        shield.cubicTo(7.9, 19.0, 5.0, 15.5, 5.0, 11.2);
        shield.lineTo(5.0, 5.8);
        shield.closeSubpath();
        p.drawPath(shield);
        p.drawLine(QPointF(8.8, 12.0), QPointF(11.0, 14.2));
        p.drawLine(QPointF(11.0, 14.2), QPointF(15.4, 9.8));
        break;
    }
    case Kind::FileText: {
        QPainterPath page;
        page.moveTo(6.4, 3.4);
        page.lineTo(13.6, 3.4);
        page.lineTo(18.6, 8.4);
        page.lineTo(18.6, 19.0);
        page.quadTo(18.6, 20.6, 17.0, 20.6);
        page.lineTo(7.0, 20.6);
        page.quadTo(5.4, 20.6, 5.4, 19.0);
        page.lineTo(5.4, 5.0);
        page.quadTo(5.4, 3.4, 6.4, 3.4);
        page.closeSubpath();
        p.drawPath(page);
        p.drawLine(QPointF(13.6, 3.4), QPointF(13.6, 8.4));
        p.drawLine(QPointF(13.6, 8.4), QPointF(18.6, 8.4));
        p.drawLine(QPointF(8.4, 12.2), QPointF(15.6, 12.2));
        p.drawLine(QPointF(8.4, 15.8), QPointF(14.2, 15.8));
        break;
    }
    case Kind::Flask: {
        p.drawLine(QPointF(9.0, 3.6), QPointF(15.0, 3.6));
        QPainterPath flask;
        flask.moveTo(10.0, 3.6);
        flask.lineTo(10.0, 9.2);
        flask.lineTo(5.2, 18.2);
        flask.quadTo(4.2, 20.4, 6.5, 20.4);
        flask.lineTo(17.5, 20.4);
        flask.quadTo(19.8, 20.4, 18.8, 18.2);
        flask.lineTo(14.0, 9.2);
        flask.lineTo(14.0, 3.6);
        p.drawPath(flask);
        p.drawLine(QPointF(7.4, 15.2), QPointF(16.6, 15.2));
        break;
    }
    case Kind::Sliders: {
        const qreal ys[3] = {6.2, 12.0, 17.8};
        const qreal xs[3] = {9.0, 15.2, 10.4};
        for (int i = 0; i < 3; ++i) {
            p.drawLine(QPointF(4.2, ys[i]), QPointF(xs[i] - 2.6, ys[i]));
            p.drawLine(QPointF(xs[i] + 2.6, ys[i]), QPointF(19.8, ys[i]));
            p.drawEllipse(QPointF(xs[i], ys[i]), 2.2, 2.2);
        }
        break;
    }
    case Kind::HelpCircle: {
        p.drawEllipse(QPointF(12.0, 12.0), 8.8, 8.8);
        fillEllipse(QPointF(12.0, 8.2), 1.05, 1.05);
        p.drawLine(QPointF(12.0, 11.4), QPointF(12.0, 16.8));
        break;
    }
    case Kind::Grid: {
        p.drawRoundedRect(QRectF(4.0, 4.0, 6.6, 6.6), 1.6, 1.6);
        p.drawRoundedRect(QRectF(13.4, 4.0, 6.6, 6.6), 1.6, 1.6);
        p.drawRoundedRect(QRectF(4.0, 13.4, 6.6, 6.6), 1.6, 1.6);
        p.drawRoundedRect(QRectF(13.4, 13.4, 6.6, 6.6), 1.6, 1.6);
        break;
    }
    case Kind::List: {
        const qreal ys[3] = {6.4, 12.0, 17.6};
        for (int i = 0; i < 3; ++i) {
            fillEllipse(QPointF(4.9, ys[i]), 1.25, 1.25);
            p.drawLine(QPointF(8.6, ys[i]), QPointF(20.0, ys[i]));
        }
        break;
    }
    }
}

inline QPixmap pixmap(Kind kind, int px, const QColor& color) {
    if (px <= 0) px = 1;
    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.scale(px / 24.0, px / 24.0);
    draw(p, kind, color);
    p.end();
    return pm;
}

inline QIcon make(Kind kind, const QColor& color) {
    QIcon icon;
    for (int px : {16, 18, 20, 24, 32, 36, 40}) {
        QPixmap pm = pixmap(kind, px, color);
        pm.setDevicePixelRatio(1.0);
        icon.addPixmap(pm);
    }
    return icon;
}

}  // namespace msf::icons
