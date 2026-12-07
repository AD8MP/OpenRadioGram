// Map tab: US states and Canadian provinces with the ARRL NTS regions outlined and named.
#include "map.h"
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QToolTip>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <functional>

using namespace mapdata;

namespace {
// One colour per region; neighbouring regions differ.
const char *REGION_COLOUR[13] = {"#9a9a9a", "#4e79a7", "#f28e2b", "#59a14f", "#edc948", "#e15759", "#b07aa1",
                                 "#76b7b2", "#9c755f", "#ff9da7", "#8cd17d", "#d4a6c8", "#f1ce63"};

QColor mix(const QColor &a, const QColor &b, double t) {
    return QColor::fromRgbF(a.redF() * (1 - t) + b.redF() * t, a.greenF() * (1 - t) + b.greenF() * t,
                            a.blueF() * (1 - t) + b.blueF() * t);
}
bool dark_palette(const QPalette &p) { return p.color(QPalette::Window).lightness() < 128; }

// Region fill, toned to the theme so labels stay readable.
QColor region_fill(int region, const QPalette &p, bool strong = false) {
    QColor bg = p.color(QPalette::Base);
    QColor c(REGION_COLOUR[std::clamp(region, 0, 12)]);
    double keep = dark_palette(p) ? (strong ? 0.75 : 0.45) : (strong ? 0.85 : 0.55);
    return mix(bg, c, keep);
}

QPainterPath rings_path(int first, int count) {
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    for (int r = first; r < first + count; ++r) {
        int start = RINGS[r][0], n = RINGS[r][1];
        QPolygonF poly;
        poly.reserve(n + 1);
        for (int i = 0; i < n; ++i) poly << QPointF(POINTS[2 * (start + i)], POINTS[2 * (start + i) + 1]);
        poly << poly.first();
        path.addPolygon(poly);
    }
    return path;
}

void halo_text(QPainter &p, const QPointF &centre, const QString &text, const QColor &fg, const QColor &halo) {
    QFontMetricsF fm(p.font());
    QPointF at(centre.x() - fm.horizontalAdvance(text) / 2, centre.y() + (fm.ascent() - fm.descent()) / 2);
    QPainterPath path;
    path.addText(at, p.font(), text);
    p.setPen(QPen(halo, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
    p.setPen(Qt::NoPen);
    p.setBrush(fg);
    p.drawPath(path);
}

class MapView : public QWidget {
public:
    std::function<void(int)> on_pick;
    int selected = 0;

    MapView() {
        setMouseTracking(true);
        setMinimumSize(300, 200);
        setFocusPolicy(Qt::StrongFocus);
        for (int i = 0; i < SHAPE_COUNT; ++i) shapes << rings_path(SHAPES[i].ring_first, SHAPES[i].ring_count);
        for (int i = 0; i < REGION_COUNT; ++i) regions << rings_path(REGIONS[i].ring_first, REGIONS[i].ring_count);
        // Fit the states and provinces; the far-north territories may run off the top.
        for (int i = 0; i < SHAPE_COUNT; ++i)
            if (SHAPES[i].kind < 2 || QString(SHAPES[i].code) == "YT") home = home.united(shapes[i].boundingRect());
    }
    void fit() {
        zoom = 1;
        centre = home.center();
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QPalette &pal = palette();
        bool dk = dark_palette(pal);
        QColor water = mix(pal.color(QPalette::Window), QColor("#4d8fd6"), dk ? 0.12 : 0.10);
        QColor text = pal.color(QPalette::WindowText);
        p.fillRect(rect(), water);
        QTransform t = view();
        p.setTransform(t);
        QColor other = mix(water, text, 0.10);
        QPen state_pen(mix(pal.color(QPalette::Base), text, dk ? 0.55 : 0.50), 0.8);
        state_pen.setCosmetic(true);
        for (int i = 0; i < SHAPE_COUNT; ++i) {
            const MapShape &s = SHAPES[i];
            if (s.kind == 3) {
                p.setPen(Qt::NoPen);
                p.setBrush(other);
            } else {
                p.setPen(state_pen);
                p.setBrush(region_fill(s.region, pal, s.region > 0 && s.region == selected));
            }
            p.drawPath(shapes[i]);
        }
        QPen region_pen(text, 2.6);
        region_pen.setCosmetic(true);
        region_pen.setJoinStyle(Qt::RoundJoin);
        p.setPen(region_pen);
        p.setBrush(Qt::NoBrush);
        for (const auto &r : regions) p.drawPath(r);
        // Hawaii is shown in a box, away from its true place.
        QRectF hi(QPointF(HAWAII_INSET[0], HAWAII_INSET[1]), QPointF(HAWAII_INSET[2], HAWAII_INSET[3]));
        QPen inset_pen(mix(water, text, 0.55), 1, Qt::DashLine);
        inset_pen.setCosmetic(true);
        p.setPen(inset_pen);
        p.drawRect(hi);
        p.resetTransform();

        double scale = t.m11();
        QFont small = font();
        small.setPointSizeF(std::max(7.0, font().pointSizeF() - 0.5));
        p.setFont(small);
        QFontMetricsF fm(small);
        QColor halo_light = mix(pal.color(QPalette::Base), water, 0.2);
        p.setFont(small);
        halo_text(p, t.map(QPointF(hi.center().x(), hi.bottom())) + QPointF(0, fm.height() * 0.8), "Hawaii (inset)",
                  mix(text, water, 0.25), halo_light);
        // Region names first; state and province names then keep clear of them.
        QFont big = font();
        big.setBold(true);
        big.setPointSizeF(font().pointSizeF() * 1.25);
        QFontMetricsF bm(big);
        QColor strong = dk ? QColor("#ffffff") : QColor("#000000");
        QList<QRectF> taken;
        struct Lab { QPointF at; int region; };
        QList<Lab> region_labels;
        for (int i = 0; i < REGION_COUNT; ++i) {
            const MapRegion &r = REGIONS[i];
            QPointF at = t.map(QPointF(r.label_x, r.label_y));
            QPointF anchor = t.map(QPointF(r.anchor_x, r.anchor_y));
            double w = bm.horizontalAdvance(QString("Region %1").arg(r.number)) + 6;
            QRectF box(at.x() - w / 2, at.y() - bm.height() * 1.05, w, bm.height() * 2.1);
            if (QLineF(at, anchor).length() > bm.height() * 1.5) {
                QPen leader(strong, 1.2);
                p.setPen(leader);
                QPointF from(at.x(), anchor.y() < at.y() ? box.top() : box.bottom());
                p.drawLine(from, anchor);
                p.setBrush(strong);
                p.drawEllipse(anchor, 2.5, 2.5);
            }
            taken << box;
            region_labels << Lab{at, r.number};
        }
        for (int i = 0; i < SHAPE_COUNT; ++i) {
            const MapShape &s = SHAPES[i];
            QPointF at = t.map(QPointF(s.label_x, s.label_y));
            if (!rect().contains(at.toPoint())) continue;
            double w = s.width * scale, h = s.height * scale;
            QString name = QString::fromUtf8(s.name), code = s.code;
            if (s.kind == 3) {
                if (w > fm.horizontalAdvance(name) * 2) halo_text(p, at, name, mix(text, water, 0.45), water);
                continue;
            }
            // Try the label's own spot, then just below or above it.
            QPointF base = at;
            auto fits = [&](const QString &l) {
                double lw = fm.horizontalAdvance(l);
                for (double dy : {0.0, 1.1, -1.1}) {
                    QPointF c = base + QPointF(0, dy * fm.height());
                    QRectF r(c.x() - lw / 2, c.y() - fm.height() / 2, lw, fm.height());
                    bool clear = std::none_of(taken.begin(), taken.end(), [&](const QRectF &q) { return q.intersects(r); });
                    if (clear) {
                        taken << r;
                        at = c;
                        return true;
                    }
                }
                return false;
            };
            QString label;
            if (fm.horizontalAdvance(name) < w * 0.85 && fm.height() * 1.5 < h && fits(name)) label = name;
            else if (fm.horizontalAdvance(code) < std::max(w, 14.0) * 1.3 && fits(code)) label = code;
            else continue;
            halo_text(p, at, label, text, region_fill(s.region, pal));
        }
        p.setFont(big);
        for (const Lab &l : region_labels) {
            const MapRegion &r = REGIONS[l.region - 1];
            QColor halo = region_fill(r.number, pal, r.number == selected);
            halo_text(p, l.at - QPointF(0, bm.height() * 0.45), QString("Region %1").arg(r.number), strong, halo);
            halo_text(p, l.at + QPointF(0, bm.height() * 0.55), r.net, strong, halo);
        }
        p.setFont(small);
        p.setPen(mix(text, water, 0.35));
        p.drawText(rect().adjusted(8, 4, -8, -4), Qt::AlignLeft | Qt::AlignBottom,
                   "Scroll to zoom, drag to move, double-click to fit. Thin lines: states and provinces. "
                   "Thick lines: NTS regions.");
    }
    void wheelEvent(QWheelEvent *e) override {
        QPointF before = view().inverted().map(e->position());
        double f = std::pow(1.0015, e->angleDelta().y());
        zoom = std::clamp(zoom * f, 1.0, 40.0);
        QPointF after = view().inverted().map(e->position());
        centre += before - after;
        update();
    }
    void mousePressEvent(QMouseEvent *e) override {
        drag_from = e->position();
        dragged = false;
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (e->buttons() & Qt::LeftButton) {
            QPointF d = e->position() - drag_from;
            if (d.manhattanLength() > 3 || dragged) {
                dragged = true;
                centre -= d / view().m11();
                drag_from = e->position();
                update();
            }
        }
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (dragged) return;
        int s = shape_at(e->position());
        int r = s >= 0 ? SHAPES[s].region : 0;
        selected = r == selected ? 0 : std::max(r, 0);
        if (on_pick) on_pick(selected);
        update();
    }
    void mouseDoubleClickEvent(QMouseEvent *) override { fit(); }
    void keyPressEvent(QKeyEvent *e) override {
        if (e->key() == Qt::Key_Plus || e->key() == Qt::Key_Equal) zoom = std::min(40.0, zoom * 1.25);
        else if (e->key() == Qt::Key_Minus) zoom = std::max(1.0, zoom / 1.25);
        else if (e->key() == Qt::Key_Home) zoom = 1, centre = home.center();
        else return QWidget::keyPressEvent(e);
        update();
    }
    bool event(QEvent *e) override {
        if (e->type() == QEvent::ToolTip) {
            auto *he = static_cast<QHelpEvent *>(e);
            int s = shape_at(he->pos());
            if (s < 0 || SHAPES[s].kind == 3) {
                QToolTip::hideText();
                return true;
            }
            const MapShape &m = SHAPES[s];
            QString tip = QString("%1 (%2)").arg(QString::fromUtf8(m.name), m.code);
            if (m.region > 0) {
                const MapRegion &r = REGIONS[m.region - 1];
                tip += QString("\nRegion %1, %2, %3").arg(r.number).arg(r.net, r.area);
            } else {
                tip += "\nNot listed in an NTS region";
            }
            QToolTip::showText(he->globalPos(), tip, this);
            return true;
        }
        if (e->type() == QEvent::PaletteChange) update();
        return QWidget::event(e);
    }

private:
    QList<QPainterPath> shapes, regions;
    QRectF home;
    QPointF centre;
    double zoom = 1;
    QPointF drag_from;
    bool dragged = false;

    QTransform view() const {
        if (centre.isNull()) const_cast<MapView *>(this)->centre = home.center();
        double s = std::min((width() - 16) / home.width(), (height() - 28) / home.height()) * zoom;
        QTransform t;
        t.translate(width() / 2.0, (height() - 12) / 2.0);
        t.scale(s, s);
        t.translate(-centre.x(), -centre.y());
        return t;
    }
    int shape_at(const QPointF &pos) const {
        QPointF d = view().inverted().map(pos);
        for (int i = 0; i < SHAPE_COUNT; ++i)
            if (shapes[i].contains(d)) return i;
        return -1;
    }
};

// Colour chip for the legend; repaints with the theme.
class Swatch : public QWidget {
public:
    int region;
    explicit Swatch(int r) : region(r) { setFixedSize(18, 14); }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setPen(palette().color(QPalette::WindowText));
        p.setBrush(region_fill(region, palette()));
        p.drawRect(rect().adjusted(0, 0, -1, -1));
    }
};
} // namespace

void build_map_tab(QWidget *page) {
    auto *row = new QHBoxLayout(page);
    row->setContentsMargins(0, 0, 0, 0);
    auto *map = new MapView;
    row->addWidget(map, 1);

    auto *side = new QWidget;
    auto *col = new QVBoxLayout(side);
    col->setContentsMargins(8, 4, 8, 4);
    auto *title = new QLabel("<b>ARRL NTS Regions</b>");
    col->addWidget(title);
    auto *intro = new QLabel("Click a region on the map or here to highlight it.");
    intro->setWordWrap(true);
    col->addWidget(intro);
    QList<QWidget *> rows;
    for (int i = 0; i < REGION_COUNT; ++i) {
        const MapRegion &r = REGIONS[i];
        auto *w = new QWidget;
        w->setCursor(Qt::PointingHandCursor);
        auto *g = new QHBoxLayout(w);
        g->setContentsMargins(2, 2, 2, 2);
        g->addWidget(new Swatch(r.number), 0, Qt::AlignTop);
        QString codes = QString(r.codes).replace(' ', ", ");
        auto *lbl = new QLabel(QString("<b>Region %1 (%2)</b> %3<br>%4").arg(r.number).arg(r.net, r.area, codes));
        lbl->setWordWrap(true);
        lbl->setTextFormat(Qt::RichText);
        g->addWidget(lbl, 1);
        col->addWidget(w);
        rows << w;
        int num = r.number;
        struct Click : QObject {
            std::function<void()> f;
            bool eventFilter(QObject *, QEvent *e) override {
                if (e->type() == QEvent::MouseButtonRelease) f();
                return false;
            }
        };
        auto *c = new Click;
        c->setParent(w);
        c->f = [map, num]() {
            map->selected = map->selected == num ? 0 : num;
            if (map->on_pick) map->on_pick(map->selected);
            map->update();
        };
        w->installEventFilter(c);
        lbl->installEventFilter(c);
    }
    map->on_pick = [rows](int sel) {
        for (int i = 0; i < rows.size(); ++i) {
            rows[i]->setAutoFillBackground(i + 1 == sel);
            rows[i]->setBackgroundRole(QPalette::Highlight);
            for (QLabel *l : rows[i]->findChildren<QLabel *>())
                l->setForegroundRole(i + 1 == sel ? QPalette::HighlightedText : QPalette::WindowText);
        }
    };
    auto *note = new QLabel(
        "Region 11 is Eastern Canada. Its net (ECN) has stopped meeting; since November 2008 its traffic "
        "goes through the Second Region Net (2RN).<br><br>Yukon, Northwest Territories and Nunavut are "
        "not listed in an NTS region (grey).<br><br>Hover over a state or province for its name and "
        "region.<br><br>Map: Natural Earth (public domain). Regions: ARRL NTS routing table.");
    note->setWordWrap(true);
    note->setProperty("dim", true);
    col->addSpacing(6);
    col->addWidget(note);
    col->addStretch(1);
    auto *scroll = new QScrollArea;
    scroll->setWidget(side);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setFixedWidth(280);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    row->addWidget(scroll);
}
