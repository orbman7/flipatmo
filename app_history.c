/* History report and trend screens, with the thread that reads the CSV files. */
#include "app.h"

#define REPORT_DAYS 366 /* including today */

const ReportPeriod report_periods[REPORT_PERIODS] = {
    {"3h", 3},
    {"6h", 6},
    {"24h", 24},
    {"7d", 7 * 24},
    {"All", 0},
};

static void report_line(const char* line, void* context) {
    App* app = context;
    NetatmoRecord record;
    if(!netatmo_record_parse(line, &record) || is_blocked(app, record.id)) return;
    if(record.time < app->report_start) return;
    netatmo_record_calibrate(&record, app->history_cal, app->history_cal_count);
    netatmo_report_add(app->report, &record);
}

/* day: since 2000-01-01, as in netatmo_time() */
static void csv_path_of_day(uint32_t day, char* out, size_t size) {
    char date[20];
    netatmo_time_format(day * SECONDS_PER_DAY, date, sizeof(date));
    snprintf(out, size, APP_DATA_PATH("%.10s.csv"), date);
}

static void history_report(App* app) {
    DateTime now;
    furi_hal_rtc_get_datetime(&now);
    uint32_t time = netatmo_time(now.year, now.month, now.day, now.hour, now.minute, now.second);
    uint32_t today = time / SECONDS_PER_DAY;
    const uint32_t span = report_periods[app->report_period].hours * 3600u;
    app->report_start = span && time > span ? time - span : 0;
    const uint32_t max_age = app->report_start ? today - app->report_start / SECONDS_PER_DAY :
                                                 REPORT_DAYS - 1;
    /* One bit for each day with a file, by its age: takes little memory. */
    uint8_t days[(REPORT_DAYS + 7) / 8] = {0};
    uint16_t count = 0;
    Storage* storage = furi_record_open(RECORD_STORAGE);
    File* dir = storage_file_alloc(storage);
    if(storage_dir_open(dir, STORAGE_APP_DATA_PATH_PREFIX)) {
        FileInfo info;
        char name[32];
        while(storage_dir_read(dir, &info, name, sizeof(name))) {
            uint32_t date = netatmo_csv_date(name);
            if(!date || file_info_is_dir(&info)) continue;
            uint32_t day = netatmo_time(date / 10000, date / 100 % 100, date % 100, 0, 0, 0) /
                           SECONDS_PER_DAY;
            uint32_t age = today - day; /* huge for a day in the future */
            if(age > max_age || (days[age / 8] & (1 << age % 8))) continue;
            days[age / 8] |= 1 << age % 8;
            count++;
        }
    }
    storage_dir_close(dir);
    storage_file_free(dir);
    furi_record_close(RECORD_STORAGE);

    app->report_files = count;
    for(uint16_t age = REPORT_DAYS; age-- > 0 && !app->history_cancel;) {
        if(!(days[age / 8] & (1 << age % 8))) continue;
        char path[48];
        csv_path_of_day(today - age, path, sizeof(path));
        csv_feed(app, path, app->report_start, 0, &app->history_cancel, report_line, app);
        app->report_files_done++;
    }
    netatmo_report_finish(app->report);
    netatmo_report_overview(app->report, &app->report_overview);
    if(app->history_cancel) return;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    app->report_ready = true;
    furi_mutex_release(app->mutex);
    refresh_view(app->view_report);
}

static void trend_line(const char* line, void* context) {
    App* app = context;
    NetatmoRecord record;
    if(!netatmo_record_parse(line, &record) || record.id != app->trend_new->id) return;
    netatmo_record_calibrate(&record, app->history_cal, app->history_cal_count);
    netatmo_trend_add(app->trend_new, &record);
}

/* start <= time < end */
static void trend_read(App* app, uint32_t start, uint32_t end) {
    for(uint32_t day = start / SECONDS_PER_DAY; day <= (end - 1) / SECONDS_PER_DAY; ++day) {
        char path[48];
        csv_path_of_day(day, path, sizeof(path));
        csv_feed(app, path, start, end, &app->history_cancel, trend_line, app);
    }
}

static void history_trend(App* app) {
    uint32_t start = app->trend_new->start;
    uint32_t span = app->trend_new->span;
    trend_read(app, start, start + span);
    /* For the left edge of the graphs.  Mostly the last minutes before are enough. */
    const uint32_t earlier[] = {MIN(30u * 60, span), span};
    for(uint8_t i = 0; i < COUNT_OF(earlier) && !app->history_cancel; ++i) {
        if(start <= earlier[i] || !netatmo_trend_needs_earlier(app->trend_new)) break;
        trend_read(app, start - earlier[i], start);
    }
    if(app->history_cancel) return;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    NetatmoTrend* shown = app->trend;
    app->trend = app->trend_new;
    app->trend_new = shown;
    furi_mutex_release(app->mutex);
    refresh_view(app->view_trend);
}

static int32_t history_thread_callback(void* context) {
    App* app = context;
    uint32_t start = furi_get_tick();
    if(app->report) {
        history_report(app);
    } else {
        history_trend(app);
    }
    FURI_LOG_I(
        TAG,
        "history %s in %lu ms%s",
        app->report ? "report" : "trend",
        (unsigned long)(furi_get_tick() - start),
        app->history_cancel ? ", cancelled" : "");
    app->history_busy = false;
    return 0;
}

/* Waits for the piece being read at most. */
static void history_stop(App* app) {
    if(!app->history_thread) return;
    app->history_cancel = true;
    furi_thread_join(app->history_thread);
    furi_thread_free(app->history_thread);
    app->history_thread = NULL;
    app->history_cancel = false;
}

/* Builds app->report if there is one, otherwise app->trend_new. */
static void history_start(App* app) {
    memcpy(app->history_cal, app->co2_cal, sizeof(app->history_cal));
    app->history_cal_count = app->co2_cal_count;
    app->history_busy = true;
    app->history_thread =
        furi_thread_alloc_ex("NetatmoHistory", 3072, history_thread_callback, app);
    furi_thread_set_priority(app->history_thread, FuriThreadPriorityLow);
    furi_thread_start(app->history_thread);
}

static const char* const units[] = {"C", "ppm", "%", "km/h", "C", "%"}; /* by NetatmoMetric */

static bool is_temp(NetatmoMetric metric) {
    return metric == NetatmoMetricTemp || metric == NetatmoMetricTarget;
}

static void format_metric(
    NetatmoMetric metric,
    int32_t tenths,
    bool fahrenheit,
    bool whole,
    char* out,
    size_t size) {
    if(is_temp(metric) && fahrenheit) tenths = netatmo_tenths_fahrenheit(tenths);
    if(whole || metric == NetatmoMetricCo2 || metric == NetatmoMetricHumidity ||
       metric == NetatmoMetricOpen) {
        snprintf(out, size, "%ld", (long)netatmo_tenths_round(tenths));
        return;
    }
    uint32_t value = tenths < 0 ? -tenths : tenths;
    snprintf(
        out,
        size,
        "%s%lu.%lu",
        tenths < 0 ? "-" : "",
        (unsigned long)(value / 10),
        (unsigned long)(value % 10));
}

/* The device on the left, its kind and the text on the right.  A long kind is shortened if
 * the device would not fit.  Leaves FontSecondary.  The caller holds the mutex. */
static void
    draw_header(Canvas* canvas, const App* app, uint32_t id, NetatmoKind kind, const char* info) {
    char device[NETATMO_NAME_SIZE];
    char text[32];
    format_device(app, id, device, sizeof(device));
    canvas_set_font(canvas, FontPrimary);
    const uint16_t needed = canvas_string_width(canvas, device);
    canvas_set_font(canvas, FontSecondary);
    snprintf(text, sizeof(text), "%s %s", netatmo_kind_name(kind), info);
    if(needed + canvas_string_width(canvas, text) > 120) {
        const char* name = kind == NetatmoKindThermostat ? "Therm." :
                           kind == NetatmoKindOther      ? "Unkn." :
                                                           netatmo_kind_name(kind);
        snprintf(text, sizeof(text), "%s %s", name, info);
    }
    uint8_t width = 120 - canvas_string_width(canvas, text);
    canvas_set_font(canvas, FontPrimary);
    draw_fitted(canvas, 2, 10, width, device);
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, text);
}

void report_open(App* app) {
    history_stop(app);
    NetatmoReport* report = malloc(sizeof(NetatmoReport));
    memset(report, 0, sizeof(NetatmoReport));
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    app->report = report;
    app->report_ready = false;
    app->report_files = 0;
    app->report_files_done = 0;
    app->report_module = 0;
    app->report_page = 0;
    furi_mutex_release(app->mutex);
    history_start(app);
    view_dispatcher_switch_to_view(app->dispatcher, ViewIdReport);
}

void report_close(App* app) {
    history_stop(app);
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    NetatmoReport* report = app->report;
    app->report = NULL;
    furi_mutex_release(app->mutex);
    free(report);
}

/* The pages of a module: a summary, one for each kind of value it has, how well it and its
 * base heard each other, and the calibration of a CO2 module. */
typedef enum {
    ReportPageSummary,
    ReportPageMetric, /* + NetatmoMetric */
    ReportPageLink = ReportPageMetric + NetatmoMetricCount,
    ReportPageCalibration,
    ReportPageCount,
} ReportPage;

static bool report_has_page(const NetatmoReportModule* module, uint8_t page) {
    if(page == ReportPageSummary) return true;
    if(page == ReportPageLink) return module->to_base.total || module->to_module.total;
    if(page == ReportPageCalibration) return module->kind == NetatmoKindIndoor;
    return module->stats[page - ReportPageMetric].count > 0;
}

static void draw_report_overview(Canvas* canvas, const App* app) {
    const NetatmoOverview* all = &app->report_overview;
    char line[40];
    char time[24];
    canvas_draw_str(canvas, 2, 10, "History");
    canvas_set_font(canvas, FontSecondary);
    uint16_t days = app->report_files;
    if(report_periods[app->report_period].hours) {
        snprintf(line, sizeof(line), "Last %s", report_periods[app->report_period].name);
    } else {
        snprintf(line, sizeof(line), "%u day%s", days, days == 1 ? "" : "s");
    }
    canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, line);
    canvas_draw_line(canvas, 0, 13, 127, 13);

    canvas_draw_str(canvas, 2, 22, "From");
    netatmo_time_pretty(all->first, true, time, sizeof(time));
    canvas_draw_str(canvas, 30, 22, time);
    canvas_draw_str(canvas, 2, 31, "To");
    netatmo_time_pretty(all->last, true, time, sizeof(time));
    canvas_draw_str(canvas, 30, 31, time);
    int length =
        snprintf(line, sizeof(line), "%u module%s", all->modules, all->modules == 1 ? "" : "s");
    if(all->bases) {
        length += snprintf(
            line + length,
            sizeof(line) - length,
            ", %u base%s",
            all->bases,
            all->bases == 1 ? "" : "s");
    }
    if(all->unknown) {
        snprintf(line + length, sizeof(line) - length, ", %u other", all->unknown);
    }
    canvas_draw_str(canvas, 2, 42, line);
    uint8_t blocked = 0;
    for(uint8_t i = 0; i < BLOCK_MAX; ++i) {
        if(app->blocked[i]) blocked++;
    }
    snprintf(line, sizeof(line), "Blocked devices: %u", blocked);
    canvas_draw_str(canvas, 2, 51, line);
    snprintf(line, sizeof(line), "%lu records", (unsigned long)all->records);
    canvas_draw_str(canvas, 2, 60, line);
    /* More below */
    for(uint8_t i = 0; i < 4; ++i)
        canvas_draw_line(canvas, 120 - i, 60 - i, 120 + i, 60 - i);
}

static void draw_report_summary(Canvas* canvas, const NetatmoReportModule* module) {
    char line[40];
    char time[24];
    canvas_draw_str(canvas, 2, 24, "First");
    netatmo_time_pretty(module->first, true, time, sizeof(time));
    canvas_draw_str(canvas, 30, 24, time);
    canvas_draw_str(canvas, 2, 34, "Last");
    netatmo_time_pretty(module->last, true, time, sizeof(time));
    canvas_draw_str(canvas, 30, 34, time);
    snprintf(line, sizeof(line), "%lu records", (unsigned long)module->records);
    canvas_draw_str(canvas, 2, 44, line);
    const uint8_t free_width = 120 - canvas_string_width(canvas, line);
    for(uint8_t i = 0; i < NetatmoMetricCount; ++i) {
        if(!module->stats[i].count) continue;
        canvas_draw_str_aligned(canvas, 126, 44, AlignRight, AlignBottom, "Values >");
        break;
    }
    if(module->cycle_ms) {
        const NetatmoSystem system = netatmo_cycle_system(module->cycle_ms);
        const char* name = system == NetatmoSystemHeating ? "Heating " :
                           system == NetatmoSystemWeather ? "Weather " :
                                                            "Cycle ";
        snprintf(
            line,
            sizeof(line),
            "%s%lu.%03lu s%s",
            name,
            (unsigned long)(module->cycle_ms / 1000),
            (unsigned long)(module->cycle_ms % 1000),
            report_has_page(module, ReportPageLink) ? " >" : "");
        const char* text = line;
        if(canvas_string_width(canvas, text) > free_width) text += strlen(name);
        canvas_draw_str_aligned(canvas, 126, 44, AlignRight, AlignBottom, text);
    }
    if(!module->strongest) return;
    canvas_draw_str(canvas, 2, 54, "Strongest signal (closest):");
    netatmo_time_pretty(module->strongest_time, false, time, sizeof(time));
    snprintf(line, sizeof(line), "%d dBm,  %s", module->strongest, time);
    canvas_draw_str(canvas, 2, 63, line);
}

static void draw_report_share(
    Canvas* canvas,
    uint8_t y,
    bool to_base,
    const char* title,
    NetatmoShare share) {
    char line[40];
    canvas_set_font(canvas, FontSecondary);
    draw_direction(canvas, 2, y, to_base);
    canvas_draw_str(canvas, 10, y, title);
    if(!share.total) {
        canvas_draw_str(canvas, 2, y + 11, "not known");
        return;
    }
    snprintf(
        line, sizeof(line), "%lu of %lu", (unsigned long)share.missed, (unsigned long)share.total);
    canvas_draw_str_aligned(canvas, 126, y + 11, AlignRight, AlignBottom, line);
    uint32_t tenths = (uint32_t)(((uint64_t)share.missed * 1000 + share.total / 2) / share.total);
    if(share.missed && !tenths) tenths = 1;
    canvas_set_font(canvas, FontPrimary);
    snprintf(
        line,
        sizeof(line),
        "%lu.%lu%%",
        (unsigned long)(tenths / 10),
        (unsigned long)(tenths % 10));
    canvas_draw_str(canvas, 2, y + 11, line);
}

/* How often a module and its base did not hear each other; for a base with all modules */
static void draw_report_link(Canvas* canvas, const NetatmoReportModule* module) {
    const bool base = module->kind == NetatmoKindBase;
    draw_report_share(canvas, 24, true, "Missed by the base", module->to_base);
    draw_report_share(
        canvas,
        50,
        false,
        base ? "Missed by its modules" : "Missed by the module",
        module->to_module);
}

/* CO2 calibration of a module */
static void
    draw_report_calibration(Canvas* canvas, const App* app, const NetatmoReportModule* module) {
    char line[40];
    const NetatmoCo2Cal* cal =
        netatmo_co2_cal_find(app->history_cal, app->history_cal_count, module->id);
    if(!cal) {
        canvas_draw_str(canvas, 2, 26, "CO2 is not calibrated.");
        canvas_draw_str(canvas, 2, 38, "There are no ppm values yet.");
        canvas_draw_str(canvas, 2, 50, "See CO2 calib. in Config.");
        return;
    }
    char date[20];
    format_date(cal->date, date, sizeof(date));
    snprintf(line, sizeof(line), "CO2 calibrated: %s", date);
    canvas_draw_str(canvas, 2, 24, line);
    snprintf(
        line,
        sizeof(line),
        "Reference: %u ppm%s",
        cal->ppm,
        cal->ppm == NETATMO_FRESH_AIR_PPM ? " (fresh air)" : "");
    canvas_draw_str(canvas, 2, 34, line);
    snprintf(line, sizeof(line), "at raw value: %lu", (unsigned long)cal->raw);
    canvas_draw_str(canvas, 2, 43, line);
    /* calibrate_auto() waits until it is more than CO2_CAL_DAYS days old. */
    uint32_t due = netatmo_time(
        cal->date / 10000, cal->date / 100 % 100, cal->date % 100 + CO2_CAL_DAYS + 1, 0, 0, 0);
    netatmo_time_format(due, date, sizeof(date));
    snprintf(line, sizeof(line), "Automatic from: %.10s", date);
    canvas_draw_str(canvas, 2, 53, line);
    if(cal->checked) {
        format_date(cal->checked, date, sizeof(date));
    } else {
        snprintf(date, sizeof(date), "none");
    }
    snprintf(line, sizeof(line), "Last failed try: %s", date);
    canvas_draw_str(canvas, 2, 63, line);
}

/* Highest, average and lowest value, and when */
static void draw_report_metric(
    Canvas* canvas,
    const App* app,
    const NetatmoReportModule* module,
    NetatmoMetric metric) {
    static const char* const titles[] = {
        "Temperature", "CO2", "Humidity", "Wind speed", "Target temp.", "Valve open"};
    static const char* const names[] = {"max", "avg", "min"};
    const NetatmoStats* stats = &module->stats[metric];
    const int32_t values[] = {stats->max, netatmo_stats_average(stats), stats->min};
    const uint32_t times[] = {stats->max_time, 0, stats->min_time};
    bool fahrenheit = is_temp(metric) && app->fahrenheit;
    char line[40];
    snprintf(line, sizeof(line), "%s, %s", titles[metric], fahrenheit ? "F" : units[metric]);
    canvas_draw_str(canvas, 2, 24, line);
    for(uint8_t i = 0; i < 3; ++i) {
        uint8_t y = 37 + i * 12;
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str(canvas, 2, y, names[i]);
        if(times[i]) {
            netatmo_time_pretty(times[i], false, line, sizeof(line));
            canvas_draw_str_aligned(canvas, 126, y, AlignRight, AlignBottom, line);
        }
        canvas_set_font(canvas, FontPrimary);
        format_metric(metric, values[i], app->fahrenheit, false, line, sizeof(line));
        canvas_draw_str(canvas, 26, y, line);
    }
}

/* One dot for each page, the current one larger.  This place is free on all pages. */
static void draw_report_dots(Canvas* canvas, const NetatmoReportModule* module, uint8_t current) {
    uint8_t x = 124;
    for(uint8_t page = ReportPageCount; page > 0; --page) {
        if(!report_has_page(module, page - 1)) continue;
        if(page - 1 == current) {
            canvas_draw_box(canvas, x, 40, 3, 3);
        } else {
            canvas_draw_dot(canvas, x + 1, 41);
        }
        x -= 5;
    }
}

void draw_report(Canvas* canvas, void* context) {
    App* app = app_from_model(context);
    canvas_clear(canvas);
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontPrimary);

    furi_mutex_acquire(app->mutex, FuriWaitForever);
    const NetatmoReport* report = app->report;
    char line[24];
    if(!report) {
        /* just closed */
    } else if(!app->report_ready) {
        uint16_t files = app->report_files;
        uint16_t done = app->report_files_done;
        canvas_draw_str_aligned(canvas, 64, 24, AlignCenter, AlignBottom, "Reading history...");
        canvas_set_font(canvas, FontSecondary);
        snprintf(line, sizeof(line), "%u of %u days", done, files);
        canvas_draw_str_aligned(canvas, 64, 37, AlignCenter, AlignBottom, line);
        canvas_draw_frame(canvas, 14, 43, 100, 7);
        if(files) canvas_draw_box(canvas, 14, 43, 100 * done / files, 7);
    } else if(!report->count) {
        canvas_draw_str_aligned(canvas, 64, 36, AlignCenter, AlignBottom, "No saved readings");
        if(report_periods[app->report_period].hours) {
            canvas_set_font(canvas, FontSecondary);
            snprintf(
                line, sizeof(line), "in the last %s", report_periods[app->report_period].name);
            canvas_draw_str_aligned(canvas, 64, 48, AlignCenter, AlignBottom, line);
        }
    } else if(!app->report_module) {
        draw_report_overview(canvas, app);
    } else {
        const NetatmoReportModule* module = &report->modules[app->report_module - 1];
        uint8_t page = app->report_page;
        snprintf(
            line,
            sizeof(line),
            "%u/%u%s",
            app->report_module,
            report->count,
            report->full ? "+" : "");
        draw_header(canvas, app, module->id, module->kind, line);
        canvas_draw_line(canvas, 0, 13, 127, 13);
        if(page != ReportPageSummary) draw_report_dots(canvas, module, page);
        if(page == ReportPageSummary) {
            draw_report_summary(canvas, module);
        } else if(page == ReportPageLink) {
            draw_report_link(canvas, module);
        } else if(page == ReportPageCalibration) {
            draw_report_calibration(canvas, app, module);
        } else {
            draw_report_metric(canvas, app, module, page - ReportPageMetric);
        }
    }
    furi_mutex_release(app->mutex);
}

bool report_input_callback(InputEvent* event, void* context) {
    App* app = context;
    if(event->key == InputKeyBack) {
        if(event->type != InputTypeShort && event->type != InputTypeLong) return false;
        view_dispatcher_switch_to_view(app->dispatcher, ViewIdConfig);
        report_close(app);
        return true;
    }
    if(event->type != InputTypeShort && event->type != InputTypeRepeat) return false;

    furi_mutex_acquire(app->mutex, FuriWaitForever);
    uint8_t count = app->report && app->report_ready ? app->report->count : 0;
    if(count) {
        /* The overview comes first. */
        uint8_t screens = count + 1;
        uint8_t module = app->report_module;
        uint8_t page = app->report_page;
        if(event->key == InputKeyUp) module = (module + screens - 1) % screens;
        if(event->key == InputKeyDown) module = (module + 1) % screens;
        if(module) {
            const NetatmoReportModule* shown = &app->report->modules[module - 1];
            if(event->key == InputKeyRight) {
                do {
                    page++;
                } while(page < ReportPageCount && !report_has_page(shown, page));
                if(page == ReportPageCount) page = app->report_page;
            }
            if(event->key == InputKeyLeft && page) {
                do {
                    page--;
                } while(!report_has_page(shown, page));
            }
            /* The same page of another module, if it has that */
            if(!report_has_page(shown, page)) page = ReportPageSummary;
        } else {
            page = ReportPageSummary;
        }
        app->report_module = module;
        app->report_page = page;
    }
    furi_mutex_release(app->mutex);
    refresh_view(app->view_report);
    return true;
}

static const uint8_t trend_hours[] = {1, 3, 6, 12, 24};

/* (Re)load the selected module if it or the time span changed, soon after a new
 * reading of it was saved, or if the graph can move on by a column. */
void trend_update(App* app) {
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    uint32_t id = app->sensor_count ? app->sensors[app->selected].data.id : 0;
    furi_mutex_release(app->mutex);
    uint32_t span = trend_hours[app->trend_hours_index] * 3600;
    if(id == app->trend_id && span == app->trend_span) {
        uint32_t interval = span / NETATMO_TREND_COLUMNS;
        if(interval < 30) interval = 30;
        if(app->trend_dirty) interval = 10;
        if(app->history_busy || furi_get_tick() - app->trend_started < interval * 1000) return;
    }
    history_stop(app);
    app->trend_id = id;
    app->trend_span = span;
    app->trend_started = furi_get_tick();
    app->trend_dirty = false;
    DateTime now;
    furi_hal_rtc_get_datetime(&now);
    uint32_t time = netatmo_time(now.year, now.month, now.day, now.hour, now.minute, now.second);
    netatmo_trend_init(app->trend_new, id, time + 1 - span, span);
    history_start(app);
}

void trend_open(App* app) {
    NetatmoTrend* trends[2];
    for(uint8_t i = 0; i < 2; ++i) {
        trends[i] = malloc(sizeof(NetatmoTrend));
        netatmo_trend_init(trends[i], 0, 0, 1);
    }
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    app->trend = trends[0];
    app->trend_new = trends[1];
    furi_mutex_release(app->mutex);
    app->trend_span = 0; /* loads at once */
    trend_update(app);
    view_dispatcher_switch_to_view(app->dispatcher, ViewIdTrend);
}

void trend_close(App* app) {
    history_stop(app);
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    NetatmoTrend* trends[] = {app->trend, app->trend_new};
    app->trend = NULL;
    app->trend_new = NULL;
    furi_mutex_release(app->mutex);
    free(trends[0]);
    free(trends[1]);
}

static bool trend_graph(const NetatmoTrend* trend, uint8_t metric) {
    /* The target is a line in the graph of the temperature, if there is one. */
    if(metric == NetatmoMetricTarget && trend->metrics[NetatmoMetricTemp].stats.count)
        return false;
    return trend->metrics[metric].stats.count;
}

/* One value: the graph on the left, the numbers on the right */
static void draw_trend_metric(
    Canvas* canvas,
    const NetatmoTrend* trend,
    NetatmoMetric metric,
    uint8_t top,
    uint8_t height,
    bool inverse,
    bool fahrenheit) {
    /* Smallest range, in tenths, that fills the height: noise should look flat. */
    static const int16_t min_range[] = {10, 1000, 40, 50, 10, 1000};
    const NetatmoTrendMetric* data = &trend->metrics[metric];

    canvas_set_color(canvas, ColorBlack);
    if(inverse) {
        canvas_draw_box(canvas, 0, top, 128, height);
        canvas_set_color(canvas, ColorWhite);
    }

    int32_t edge;
    bool gap = false;
    bool has_edge = netatmo_trend_edge(trend, data, &edge, &gap);
    int32_t low = data->stats.min;
    int32_t high = data->stats.max;
    if(has_edge) {
        low = MIN(low, edge);
        high = MAX(high, edge);
    }
    int32_t target = 0;
    const bool targets = metric == NetatmoMetricTemp &&
                         netatmo_trend_target(trend, NETATMO_TREND_COLUMNS - 1, &target);
    if(targets) {
        for(uint8_t x = 0; x < NETATMO_TREND_COLUMNS; ++x) {
            if(!netatmo_trend_target(trend, x, &target)) continue;
            low = MIN(low, target);
            high = MAX(high, target);
        }
    }
    if(metric == NetatmoMetricOpen) {
        low = 0; /* always the whole scale */
        high = 1000;
    }
    int32_t range = high - low;
    if(range < min_range[metric]) {
        low -= (min_range[metric] - range) / 2;
        range = min_range[metric];
    }
    uint8_t graph_height = height - 4;
    uint8_t max_gap = netatmo_trend_max_gap(trend);
    int16_t last_x = -1;
    int16_t last_y = 0;
    for(uint8_t x = 0; x < NETATMO_TREND_COLUMNS; ++x) {
        int32_t value;
        if(x == 0 && has_edge) {
            value = edge;
        } else if(!netatmo_trend_column(data, x, &value)) {
            continue;
        }
        int16_t y = top + 2 + graph_height - 1 - (value - low) * (graph_height - 1) / range;
        if(last_x < 0) {
            canvas_draw_dot(canvas, x, y);
        } else if(x - last_x <= max_gap && !gap) {
            canvas_draw_line(canvas, last_x, last_y, x, y);
        } else {
            /* Nothing received for a while: dots in between */
            int16_t dx = x - last_x;
            int16_t dy = y - last_y;
            int16_t length = MAX(dx, abs(dy));
            for(int16_t i = 3; i < length; i += 3) {
                canvas_draw_dot(canvas, last_x + dx * i / length, last_y + dy * i / length);
            }
            canvas_draw_dot(canvas, x, y);
        }
        if(x) gap = false; /* only about the line from the edge */
        last_x = x;
        last_y = y;
    }

    for(uint8_t x = 0; targets && x < NETATMO_TREND_COLUMNS; ++x) {
        if(x % 5 > 2 || !netatmo_trend_target(trend, x, &target)) continue;
        canvas_draw_dot(
            canvas, x, top + 2 + graph_height - 1 - (target - low) * (graph_height - 1) / range);
    }

    char lowest[16];
    char highest[16];
    char text[36];
    /* Too wide, e.g. -12.3/-10.1: without decimals */
    for(uint8_t whole = 0; whole < 2; ++whole) {
        format_metric(metric, data->stats.min, fahrenheit, whole, lowest, sizeof(lowest));
        format_metric(metric, data->stats.max, fahrenheit, whole, highest, sizeof(highest));
        if(strlen(lowest) + strlen(highest) <= 8) break;
    }
    snprintf(text, sizeof(text), "%s/%s", lowest, highest);
    canvas_set_custom_u8g2_font(canvas, u8g2_font_tom_thumb_4x6_tr);
    canvas_draw_str_aligned(canvas, 127, top + 6, AlignRight, AlignBottom, text);

    /* The latest value with a small unit; the low humidity graph is just high
     * enough for both lines. */
    const char* unit = is_temp(metric) && fahrenheit ? "F" : units[metric];
    uint8_t y = top + MIN(height, 15);
    canvas_draw_str_aligned(canvas, 127, y, AlignRight, AlignBottom, unit);
    uint8_t unit_width = canvas_string_width(canvas, unit);
    format_metric(metric, data->last, fahrenheit, false, text, sizeof(text));
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, 126 - unit_width, y, AlignRight, AlignBottom, text);
    if(targets && height >= 24) { /* the current target */
        netatmo_trend_target(trend, NETATMO_TREND_COLUMNS - 1, &target);
        format_metric(metric, target, fahrenheit, false, lowest, sizeof(lowest));
        snprintf(text, sizeof(text), "to %s", lowest);
        canvas_set_custom_u8g2_font(canvas, u8g2_font_tom_thumb_4x6_tr);
        canvas_draw_str_aligned(canvas, 127, y + 8, AlignRight, AlignBottom, text);
    }
    canvas_set_color(canvas, ColorBlack);
}

void draw_trend(Canvas* canvas, void* context) {
    App* app = app_from_model(context);
    canvas_clear(canvas);
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontPrimary);

    furi_mutex_acquire(app->mutex, FuriWaitForever);
    const NetatmoTrend* trend = app->trend;
    if(trend && !app->sensor_count) {
        canvas_draw_str_aligned(canvas, 64, 32, AlignCenter, AlignBottom, "No sensor selected");
    } else if(trend) {
        const NetatmoReading* data = &app->sensors[app->selected].data;
        uint8_t hours = trend_hours[app->trend_hours_index];
        char line[24];
        snprintf(line, sizeof(line), " %uh", hours);
        draw_header(canvas, app, data->id, data->kind, line);
        canvas_draw_line(canvas, 0, 13, 127, 13);

        uint8_t count = 0;
        for(uint8_t i = 0; i < NetatmoMetricCount; ++i) {
            if(trend_graph(trend, i)) count++;
        }
        if(trend->id != data->id || trend->span != hours * 3600u) {
            canvas_draw_str_aligned(canvas, 64, 40, AlignCenter, AlignBottom, "Reading...");
        } else if(!count) {
            snprintf(line, sizeof(line), "No values in %u h", hours);
            canvas_draw_str_aligned(canvas, 64, 40, AlignCenter, AlignBottom, line);
        } else {
            /* Every other graph is inverse, which separates them.  Humidity and the
             * opening of a valve get a low one if there are others. */
            uint8_t total = 50;
            uint8_t low_height = total;
            if(count > 1 && (trend_graph(trend, NetatmoMetricHumidity) ||
                             trend_graph(trend, NetatmoMetricOpen))) {
                low_height = 14; /* no device has both */
                total -= low_height;
                count--;
            }
            uint8_t top = 14;
            bool inverse = true;
            for(uint8_t i = 0; i < NetatmoMetricCount; ++i) {
                if(!trend_graph(trend, i)) continue;
                bool is_low = i == NetatmoMetricHumidity || i == NetatmoMetricOpen;
                uint8_t height = is_low ? low_height : total / count;
                draw_trend_metric(canvas, trend, i, top, height, inverse, app->fahrenheit);
                top += height;
                inverse = !inverse;
            }
        }
    }
    furi_mutex_release(app->mutex);
}

bool trend_input_callback(InputEvent* event, void* context) {
    App* app = context;
    if(event->type != InputTypeShort && event->type != InputTypeRepeat) return false;
    switch(event->key) {
    case InputKeyLeft:
    case InputKeyBack:
        /* Only a new press: a held key would go on in the next screen. */
        if(event->type == InputTypeShort) {
            refresh_view(app->view_detail);
            view_dispatcher_switch_to_view(app->dispatcher, ViewIdDetail);
            trend_close(app);
        }
        return true;
    case InputKeyUp:
        select_previous(app);
        break;
    case InputKeyDown:
        select_next(app);
        break;
    case InputKeyOk:
        if(event->type != InputTypeShort) return true;
        app->trend_hours_index = (app->trend_hours_index + 1) % sizeof(trend_hours);
        break;
    default:
        return true;
    }
    trend_update(app);
    refresh_view(app->view_trend);
    return true;
}
