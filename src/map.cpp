// Map tab: US states and Canadian provinces with the ARRL NTS regions outlined and named.
#include "map.h"
#include "core.h"
#include <QCheckBox>
#include <QJsonObject>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScrollArea>
#include <QToolTip>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include <cstring>
#include <functional>

using namespace mapdata;

namespace {
// One colour per region; neighbouring regions differ.
const char *REGION_COLOUR[13] = {"#9a9a9a", "#4e79a7", "#f28e2b", "#59a14f", "#edc948", "#e15759", "#b07aa1",
                                 "#76b7b2", "#9c755f", "#ff9da7", "#8cd17d", "#d4a6c8", "#f1ce63"};

// Same Lambert conformal conic as tools/make_map.py, in its 0.5 km units.
const double R_EARTH = 6371.0, UNIT = 0.5;
const double LAT0 = 45 * M_PI / 180, LON0 = -96 * M_PI / 180, P1 = 33 * M_PI / 180, P2 = 60 * M_PI / 180;
const double LCC_N = std::log(std::cos(P1) / std::cos(P2)) /
                     std::log(std::tan(M_PI / 4 + P2 / 2) / std::tan(M_PI / 4 + P1 / 2));
const double LCC_F = std::cos(P1) * std::pow(std::tan(M_PI / 4 + P1 / 2), LCC_N) / LCC_N;
const double RHO0 = R_EARTH * LCC_F / std::pow(std::tan(M_PI / 4 + LAT0 / 2), LCC_N);
const double HI_SHIFT_LON = 36, HI_SHIFT_LAT = 6; // Hawaii's inset is drawn moved by this much

QPointF lcc(double lon, double lat) {
    double rho = R_EARTH * LCC_F / std::pow(std::tan(M_PI / 4 + lat * M_PI / 360), LCC_N);
    double th = LCC_N * (lon * M_PI / 180 - LON0);
    return {rho * std::sin(th) / UNIT, -(RHO0 - rho * std::cos(th)) / UNIT};
}
QPointF lcc_inverse(const QPointF &p) { // map units -> (lon, lat)
    double x = p.x() * UNIT, y = RHO0 + p.y() * UNIT;
    double rho = std::copysign(std::hypot(x, y), LCC_N);
    double th = std::atan2(x, y);
    double lat = 2 * std::atan(std::pow(R_EARTH * LCC_F / rho, 1 / LCC_N)) - M_PI / 2;
    return {(th / LCC_N + LON0) * 180 / M_PI, lat * 180 / M_PI};
}

// Maidenhead locator of the square / subsquare whose south-west corner is (lon, lat).
QString maidenhead(double lon, double lat, bool sub) {
    double x = lon + 180, y = lat + 90;
    int fx = int(x / 20), fy = int(y / 10);
    int sx = int((x - fx * 20) / 2), sy = int(y - fy * 10);
    QString s = QString(QChar('A' + fx)) + QChar('A' + fy) + QChar('0' + sx) + QChar('0' + sy);
    if (sub) {
        double ex = (x - fx * 20 - sx * 2) * 12, ey = (y - fy * 10 - sy) * 24;
        s += QChar('a' + std::clamp(int(ex + 1e-6), 0, 23));
        s += QChar('a' + std::clamp(int(ey + 1e-6), 0, 23));
    }
    return s;
}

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

QPainterPath rings_path(int first, int count, const short *points = POINTS, const int (*rings)[2] = RINGS) {
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    for (int r = first; r < first + count; ++r) {
        int start = rings[r][0], n = rings[r][1];
        QPolygonF poly;
        poly.reserve(n + 1);
        for (int i = 0; i < n; ++i) poly << QPointF(points[2 * (start + i)], points[2 * (start + i) + 1]);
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
    int state_sel = -1;   // a state or province outlined (from the Nets tab), -1 none
    bool grid = false;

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
    // Highlight region `n` (0 none) and outline `state` when given; zoom to the state, else the region.
    void show_region(int n, const QString &state) {
        selected = n;
        state_sel = -1;
        QRectF r;
        for (int i = 0; i < SHAPE_COUNT; ++i)
            if (!state.isEmpty() && SHAPES[i].kind < 3 && state.compare(SHAPES[i].code, Qt::CaseInsensitive) == 0) {
                state_sel = i;
                r = shapes[i].boundingRect();
            }
        if (r.isEmpty())
            for (int i = 0; i < REGION_COUNT; ++i)
                if (REGIONS[i].number == n) r = regions[i].boundingRect();
        if (on_pick) on_pick(selected);
        if (r.isEmpty()) {
            fit();
            return;
        }
        zoom = std::clamp(std::min(home.width() / r.width(), home.height() / r.height()) * 0.6, 1.0, 150.0);
        centre = r.center();
        update();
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
        QPen state_pen(mix(pal.color(QPalette::Base), text, dk ? 0.70 : 0.65), 1.3);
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
        // County lines once zoomed in to about state size; state borders go back on top.
        bool show_counties = t.m11() >= COUNTY_SCALE;
        QRectF seen = t.inverted().mapRect(QRectF(rect()));
        if (show_counties) {
            ensure_counties();
            // See-through dark (or light, on night themes) lines show on every region colour.
            QPen county_pen(dk ? QColor(255, 255, 255, 130) : QColor(0, 0, 0, 150), 0.7);
            county_pen.setCosmetic(true);
            p.setPen(county_pen);
            p.setBrush(Qt::NoBrush);
            for (int i = 0; i < COUNTY_COUNT; ++i)
                if (county_box[i].intersects(seen)) p.drawPath(counties[i]);
            p.setPen(state_pen);
            for (int i = 0; i < SHAPE_COUNT; ++i)
                if (SHAPES[i].kind != 3 && shapes[i].boundingRect().intersects(seen)) p.drawPath(shapes[i]);
        }
        QPen region_pen(text, 2.6);
        region_pen.setCosmetic(true);
        region_pen.setJoinStyle(Qt::RoundJoin);
        p.setPen(region_pen);
        p.setBrush(Qt::NoBrush);
        for (const auto &r : regions) p.drawPath(r);
        if (state_sel >= 0) {
            QPen sp(pal.color(QPalette::Highlight), 3.2);
            sp.setCosmetic(true);
            sp.setJoinStyle(Qt::RoundJoin);
            p.setPen(sp);
            p.drawPath(shapes[state_sel]);
            p.setPen(region_pen);
        }
        // Hawaii is shown in a box, away from its true place.
        QRectF hi(QPointF(HAWAII_INSET[0], HAWAII_INSET[1]), QPointF(HAWAII_INSET[2], HAWAII_INSET[3]));
        QPen inset_pen(mix(water, text, 0.55), 1, Qt::DashLine);
        inset_pen.setCosmetic(true);
        p.setPen(inset_pen);
        p.drawRect(hi);
        p.resetTransform();
        if (grid) {
            QPainterPath main_area;
            main_area.addRect(rect());
            QPainterPath inset_area;
            inset_area.addPolygon(t.map(QPolygonF(hi)));
            p.save();
            p.setClipPath(main_area.subtracted(inset_area));
            draw_grid(p, t, 0, 0);
            p.setClipPath(inset_area);
            draw_grid(p, t, HI_SHIFT_LON, HI_SHIFT_LAT);
            p.restore();
        }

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
        if (show_counties) {
            QFont cf = small;
            cf.setPointSizeF(std::max(6.5, small.pointSizeF() - 1));
            p.setFont(cf);
            QFontMetricsF cm(cf);
            QColor ctext = mix(text, pal.color(QPalette::Base), 0.25);
            for (int i = 0; i < COUNTY_COUNT; ++i) {
                const MapCounty &c = COUNTIES[i];
                if (!county_box[i].intersects(seen)) continue;
                QPointF at = t.map(QPointF(c.label_x, c.label_y));
                QString name = QString::fromUtf8(c.name);
                double lw = cm.horizontalAdvance(name);
                if (lw > c.width * scale * 0.9 || cm.height() * 1.3 > c.height * scale) continue;
                QRectF r(at.x() - lw / 2, at.y() - cm.height() / 2, lw, cm.height());
                if (std::any_of(taken.begin(), taken.end(), [&](const QRectF &q) { return q.intersects(r); })) continue;
                taken << r;
                int st = state_index(c.state);
                halo_text(p, at, name, ctext, region_fill(st >= 0 ? SHAPES[st].region : 0, pal));
            }
            p.setFont(small);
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
                   "Scroll to zoom, drag to move, double-click to fit. Thick lines: NTS regions; medium: states and provinces; zoom in for counties. "
                   "");
        if (grid)
            p.drawText(rect().adjusted(8, 4, -8, -4 - int(fm.height())), Qt::AlignLeft | Qt::AlignBottom,
                       "Grid: fields (EN) at full view; squares (EN91) and subsquares (EN91ab) appear as you zoom in.");
    }
    void wheelEvent(QWheelEvent *e) override {
        QPointF before = view().inverted().map(e->position());
        double f = std::pow(1.0015, e->angleDelta().y());
        zoom = std::clamp(zoom * f, 1.0, 150.0);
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
        state_sel = -1;
        if (on_pick) on_pick(selected);
        update();
    }
    void mouseDoubleClickEvent(QMouseEvent *) override { fit(); }
    void keyPressEvent(QKeyEvent *e) override {
        if (e->key() == Qt::Key_Plus || e->key() == Qt::Key_Equal) zoom = std::min(150.0, zoom * 1.25);
        else if (e->key() == Qt::Key_Minus) zoom = std::max(1.0, zoom / 1.25);
        else if (e->key() == Qt::Key_Home) zoom = 1, centre = home.center();
        else return QWidget::keyPressEvent(e);
        update();
    }
    bool event(QEvent *e) override {
        if (e->type() == QEvent::ToolTip) {
            auto *he = static_cast<QHelpEvent *>(e);
            int s = shape_at(he->pos());
            QString grid_line;
            if (grid) {
                QPointF d = view().inverted().map(QPointF(he->pos()));
                QRectF hi(QPointF(HAWAII_INSET[0], HAWAII_INSET[1]), QPointF(HAWAII_INSET[2], HAWAII_INSET[3]));
                QPointF ll = lcc_inverse(d);
                if (hi.contains(d)) ll -= QPointF(HI_SHIFT_LON, HI_SHIFT_LAT);
                if (std::abs(ll.y()) < 90 && std::abs(ll.x()) <= 180)
                    grid_line = "Grid square " + maidenhead(ll.x(), ll.y(), true);
            }
            if (s < 0 || SHAPES[s].kind == 3) {
                if (grid_line.isEmpty()) QToolTip::hideText();
                else QToolTip::showText(he->globalPos(), grid_line, this);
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
            if (m.kind == 0 && view().m11() >= COUNTY_SCALE) {
                int c = county_at(he->pos());
                if (c >= 0) {
                    QString n = QString::fromUtf8(COUNTIES[c].name), k = COUNTIES[c].kind;
                    tip += "\n" + (n.contains(k) || k == "District of Columbia" ? n : n + " " + k);
                }
            }
            if (!grid_line.isEmpty()) tip += "\n" + grid_line;
            QToolTip::showText(he->globalPos(), tip, this);
            return true;
        }
        if (e->type() == QEvent::PaletteChange) update();
        return QWidget::event(e);
    }

private:
    // Maidenhead grid: fields (20 x 10 degrees) always, squares (2 x 1) and subsquares
    // (5' x 2.5') once they are big enough on screen. shift_* moves it for the Hawaii inset.
    void draw_grid(QPainter &p, const QTransform &t, double shift_lon, double shift_lat) {
        bool dk = dark_palette(palette());
        QColor line = dk ? QColor(255, 210, 120, 150) : QColor(70, 50, 190, 140);
        QColor label = dk ? QColor(255, 220, 150) : QColor(50, 30, 160);
        QColor halo = mix(palette().color(QPalette::Base), QColor("#4d8fd6"), 0.1);
        // Visible lon/lat range, from points around the edge of the window.
        QTransform inv = t.inverted();
        double lo_lon = 1e9, hi_lon = -1e9, lo_lat = 1e9, hi_lat = -1e9;
        for (int i = 0; i <= 24; ++i) {
            double f = i / 24.0;
            for (QPointF sp : {QPointF(f * width(), 0), QPointF(f * width(), height()), QPointF(0, f * height()),
                               QPointF(width(), f * height())}) {
                QPointF ll = lcc_inverse(inv.map(sp));
                lo_lon = std::min(lo_lon, ll.x()), hi_lon = std::max(hi_lon, ll.x());
                lo_lat = std::min(lo_lat, ll.y()), hi_lat = std::max(hi_lat, ll.y());
            }
        }
        QPointF c = lcc_inverse(inv.map(QPointF(width() / 2.0, height() / 2.0)));
        if (c.y() > hi_lat) hi_lat = 89.9; // the pole can be inside the window
        lo_lon = std::max(lo_lon - shift_lon, -180.0), hi_lon = std::min(hi_lon - shift_lon, 180.0);
        lo_lat = std::max(lo_lat - shift_lat, -89.9), hi_lat = std::min(hi_lat - shift_lat, 89.9);
        if (lo_lon >= hi_lon || lo_lat >= hi_lat) return;
        auto at = [&](double lon, double lat) { return t.map(lcc(lon + shift_lon, lat + shift_lat)); };
        auto cell_px = [&](double dlon, double dlat) {
            QPointF a = at(c.x() - shift_lon, std::clamp(c.y() - shift_lat, -80.0, 80.0));
            QPointF b = at(c.x() - shift_lon + dlon, std::clamp(c.y() - shift_lat, -80.0, 80.0) + dlat);
            return QPointF(std::abs(b.x() - a.x()), std::abs(b.y() - a.y()));
        };
        QFont f = font();
        f.setPointSizeF(std::max(7.0, font().pointSizeF() - 1));
        QFontMetricsF fm(f);
        auto lines = [&](double dlon, double dlat, double width_px) {
            QPen pen(line, width_px);
            pen.setCosmetic(true);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            double l0 = std::floor((lo_lon + 180) / dlon) * dlon - 180, b0 = std::floor((lo_lat + 90) / dlat) * dlat - 90;
            int steps = 48;
            for (double lon = l0; lon <= hi_lon + 1e-9; lon += dlon) {
                QPolygonF pl;
                for (int i = 0; i <= steps; ++i) pl << at(lon, lo_lat + (hi_lat - lo_lat) * i / steps);
                p.drawPolyline(pl);
            }
            for (double lat = b0; lat <= hi_lat + 1e-9; lat += dlat) {
                QPolygonF pl;
                for (int i = 0; i <= steps * 2; ++i) pl << at(lo_lon + (hi_lon - lo_lon) * i / (steps * 2), lat);
                p.drawPolyline(pl);
            }
        };
        auto labels = [&](double dlon, double dlat, int chars, bool bold) {
            QFont lf = f;
            lf.setBold(bold);
            p.setFont(lf);
            double l0 = std::floor((lo_lon + 180) / dlon) * dlon - 180, b0 = std::floor((lo_lat + 90) / dlat) * dlat - 90;
            for (double lon = l0; lon < hi_lon; lon += dlon)
                for (double lat = b0; lat < hi_lat; lat += dlat) {
                    QString name = maidenhead(lon + dlon / 2, lat + dlat / 2, chars == 6);
                    name = name.left(chars);
                    QPointF mid = at(lon + dlon / 2, lat + dlat / 2);
                    if (rect().contains(mid.toPoint())) halo_text(p, mid, name, label, halo);
                }
        };
        QPointF sq = cell_px(2, 1), sub = cell_px(2.0 / 24, 1.0 / 24);
        double sq_label = fm.horizontalAdvance("EN99") + 6, sub_label = fm.horizontalAdvance("EN99xx") + 6;
        bool show_sq = sq.x() >= 6, show_sub = sub.x() >= 7 && sub.y() >= 5;
        if (show_sub) lines(2.0 / 24, 1.0 / 24, 0.5);
        if (show_sq) lines(2, 1, show_sub ? 1.0 : 0.6);
        lines(20, 10, 1.4);
        if (show_sub && sub.x() >= sub_label && sub.y() >= fm.height() + 2) labels(2.0 / 24, 1.0 / 24, 6, false);
        else if (show_sq && sq.x() >= sq_label && sq.y() >= fm.height() + 2) labels(2, 1, 4, show_sub);
        else labels(20, 10, 2, true);
    }

    static constexpr double COUNTY_SCALE = 0.16; // pixels per map unit (0.5 km) before counties show
    QList<QPainterPath> shapes, regions, counties;
    QList<QRectF> county_box;
    static int state_index(const char *code) {
        for (int i = 0; i < SHAPE_COUNT; ++i)
            if (!std::strcmp(SHAPES[i].code, code)) return i;
        return -1;
    }
    // The county outlines (over 3,000) are made the first time they are needed, not at start-up.
    void ensure_counties() const {
        if (!counties.isEmpty()) return;
        auto *self = const_cast<MapView *>(this);
        self->counties.reserve(COUNTY_COUNT);
        self->county_box.reserve(COUNTY_COUNT);
        for (int i = 0; i < COUNTY_COUNT; ++i) {
            self->counties << rings_path(COUNTIES[i].ring_first, COUNTIES[i].ring_count, COUNTY_POINTS, COUNTY_RINGS);
            self->county_box << self->counties.last().boundingRect();
        }
    }
    int county_at(const QPointF &pos) const {
        ensure_counties();
        QPointF d = view().inverted().map(pos);
        for (int i = 0; i < COUNTY_COUNT; ++i)
            if (county_box[i].contains(d) && counties[i].contains(d)) return i;
        return -1;
    }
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

static QPointer<QWidget> the_map;

void map_show_region(int region, const QString &state) {
    if (auto *m = static_cast<MapView *>(the_map.data())) m->show_region(region, state);
}

int map_region_of(const QString &state) {
    for (int i = 0; i < SHAPE_COUNT; ++i)
        if (SHAPES[i].kind < 3 && state.compare(SHAPES[i].code, Qt::CaseInsensitive) == 0) return std::max(SHAPES[i].region, 0);
    return 0;
}

void build_map_tab(QWidget *page) {
    auto *row = new QHBoxLayout(page);
    row->setContentsMargins(0, 0, 0, 0);
    auto *map = new MapView;
    map->setObjectName("map_view");
    the_map = map;
    row->addWidget(map, 1);

    auto *side = new QWidget;
    auto *col = new QVBoxLayout(side);
    col->setContentsMargins(8, 4, 8, 4);
    auto *title = new QLabel("<b>ARRL NTS Regions</b>");
    col->addWidget(title);
    auto *grid = new QCheckBox("Show Maidenhead grid squares");
    grid->setChecked(load_config().value("map_grid").toBool(false));
    map->grid = grid->isChecked();
    QObject::connect(grid, &QCheckBox::toggled, map, [map](bool on) {
        map->grid = on;
        QJsonObject cfg = load_config();
        cfg["map_grid"] = on;
        save_config(cfg);
        map->update();
    });
    col->addWidget(grid);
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
            map->state_sel = -1;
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
