// Nets tab: a running list of NTS and other traffic nets for the whole US, kept in the data file
// (table nts_nets). Built-in nets (consts.json NETS_SEED) are added once to each data file.
#pragma once
#include <QString>

class QWidget;
class RadiogramApp;

// Builds the Nets tab inside `page`. Sets app->nets_refresh, which reloads the list (after
// another data file is opened, or the time zone changes).
void build_nets_tab(RadiogramApp *app, QWidget *page);

namespace nets {
int days_mask(const QString &text);        // bits: 1 Sun, 2 Mon ... 64 Sat; 0 when none
QString days_text(int mask);               // "Daily", "Mon-Fri", "Sat Sun", ...
QString zone_label(const QString &stored); // "UTC", "Eastern", ... from a stored or legacy value
// Minutes after midnight UTC for `hhmm` in `zone` (today's daylight time), or -1.
int utc_minutes(const QString &hhmm, const QString &zone);
} // namespace nets
