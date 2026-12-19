#pragma once
// Map tab: US states, Canadian provinces and the ARRL NTS regions.
#include <QWidget>

namespace mapdata {
struct MapShape {
    const char *code, *name;
    int kind;   // 0 US state, 1 province, 2 territory, 3 other country (context only)
    int region; // NTS region 1-12, 0 none, -1 not US/Canada
    int ring_first, ring_count;
    float label_x, label_y, width, height;
};
struct MapRegion {
    int number;
    const char *net, *area, *codes;
    int ring_first, ring_count;
    float label_x, label_y, anchor_x, anchor_y;
};
struct MapCounty {
    const char *state, *name, *kind; // kind: County, Parish, Borough, City, ...
    int ring_first, ring_count;
    float label_x, label_y, width, height;
};
extern const int COUNTY_POINT_COUNT, COUNTY_RING_COUNT, COUNTY_COUNT;
extern const short COUNTY_POINTS[];
extern const int COUNTY_RINGS[][2];
extern const MapCounty COUNTIES[];
extern const int POINT_COUNT, RING_COUNT, SHAPE_COUNT, REGION_COUNT;
extern const short POINTS[];
extern const int RINGS[][2];
extern const MapShape SHAPES[];
extern const MapRegion REGIONS[];
extern const float HAWAII_INSET[4];
} // namespace mapdata

// Builds the Map tab's contents (map plus legend) inside `page`.
void build_map_tab(QWidget *page);
// Highlights NTS region `region` (1-12, 0 none) on the Map tab and outlines `state` when given.
void map_show_region(int region, const QString &state = QString());
// The NTS region (1-12) of a state or province code, 0 when none.
int map_region_of(const QString &state);
