/* Screensaver: shows the main value of the current list screen, or the device of the detail
 * page, in large digits or icons when no key was pressed for a while. */
#include "app.h"

/* A CO2 level above this comes with the name of its module. */
#define SAVER_NAME_PPM 800

/* A high CO2 level takes turns with the other screens. */
#define SAVER_ALERT_MS 4000

/* --- What to show ------------------------------------------------------- */

/* The detail page has the same screensaver as the list screen to locate a module. */
static ListReading saver_screen(const App* app) {
    return app->detail_shown ? ListReadingSignal : app->list_reading;
}

/* Whether a device has something recent to show on the screens for a single one */
static bool can_show(const App* app, const Sensor* sensor) {
    if(sensor->data.kind == NetatmoKindBase) return is_recent(sensor->last_seen);
    uint8_t needed = saver_screen(app) == ListReadingModule ? NetatmoFieldBattery :
                                                              NetatmoFieldTemp | NetatmoFieldWind;
    return (sensor->data.fields & needed) && is_recent(sensor->last_reading);
}

/* The nearest device to show, NULL if there is none with a recent value.  While the usual
 * one is silent, another one takes its place, but only until it is heard again.  The caller
 * holds the mutex. */
static const Sensor* nearest(App* app) {
    const Sensor* usual = sensor_find(app, app->saver_usual_id);
    bool usual_silent = usual && !(can_show(app, usual) && heard_lately(app, usual));
    uint32_t preferred = usual_silent ? app->saver_id : app->saver_usual_id;
    const Sensor* best = nearest_sensor(app, can_show, preferred);
    app->saver_id = best ? best->data.id : 0;
    if(!usual_silent) app->saver_usual_id = app->saver_id;
    return best;
}

/* The device to show: that of the open detail page, or else the nearest one.  NULL if there
 * is nothing recent.  The caller holds the mutex. */
static const Sensor* shown_sensor(App* app) {
    if(!app->detail_shown) return nearest(app);
    if(app->selected >= app->sensor_count) return NULL;
    const Sensor* sensor = &app->sensors[app->selected];
    return can_show(app, sensor) ? sensor : NULL;
}

/* Whether a device is a module of this base station; without one, all devices pass. */
static bool belongs_to(const NetatmoReading* base, const NetatmoReading* data) {
    if(!base) return true;
    for(uint8_t i = 0; i < base->link_count; ++i) {
        if(is_linked(base, data, i)) return true;
    }
    return false;
}

/* CO2 level in ppm, 0 if the module is not calibrated or the value is old */
static uint16_t recent_co2(const Sensor* sensor) {
    return co2_is_recent(sensor) ? sensor->co2_ppm : 0;
}

/* The module with the highest level, NULL if no level is known.  With a base station, only
 * its modules count.  The caller holds the mutex. */
static const Sensor* highest_co2(const App* app, const NetatmoReading* base) {
    const Sensor* highest = NULL;
    for(uint8_t i = 0; i < app->sensor_count; ++i) {
        const Sensor* sensor = &app->sensors[i];
        if(!belongs_to(base, &sensor->data)) continue;
        if(recent_co2(sensor) > (highest ? highest->co2_ppm : 0)) highest = sensor;
    }
    return highest;
}

/* The modules that a base station polls, by their type */
typedef struct {
    uint8_t outdoor;
    uint8_t indoor;
    uint8_t wind;
    uint8_t valve;
    uint8_t thermostat;
    uint8_t other; /* undocumented, or not received yet */
} ModuleTypes;

/* The types come from their own frames.  The caller holds the mutex. */
static ModuleTypes linked_types(const App* app, const NetatmoReading* base) {
    ModuleTypes types = {0};
    for(uint8_t i = 0; i < base->link_count; ++i) {
        NetatmoKind kind = NetatmoKindModule;
        for(uint8_t j = 0; j < app->sensor_count; ++j) {
            const NetatmoReading* data = &app->sensors[j].data;
            if(is_linked(base, data, i)) kind = data->kind;
        }
        if(kind == NetatmoKindOutdoor) {
            types.outdoor++;
        } else if(kind == NetatmoKindIndoor) {
            types.indoor++;
        } else if(kind == NetatmoKindWind) {
            types.wind++;
        } else if(kind == NetatmoKindValve) {
            types.valve++;
        } else if(kind == NetatmoKindThermostat) {
            types.thermostat++;
        } else {
            types.other++;
        }
    }
    return types;
}

/* Averages of the recent values */
typedef struct {
    bool outdoor;
    bool indoor;
    float outdoor_c;
    float indoor_c;
    uint16_t co2_ppm; /* of the calibrated modules, 0 = none */
} Averages;

/* Whole tenths, so that it is never printed as "-0.0" */
static float average_temp(int32_t tenths, uint8_t count) {
    return count ? netatmo_tenths_round(tenths * 10 / count) * 0.1f : 0;
}

/* Of the modules of a base station, or of all devices without one.  The caller holds the
 * mutex. */
static Averages averages(const App* app, const NetatmoReading* base) {
    int32_t outdoor_tenths = 0;
    int32_t indoor_tenths = 0;
    uint32_t ppm = 0;
    uint8_t outdoor = 0;
    uint8_t indoor = 0;
    uint8_t levels = 0;
    for(uint8_t i = 0; i < app->sensor_count; ++i) {
        const Sensor* sensor = &app->sensors[i];
        const NetatmoReading* data = &sensor->data;
        if(!belongs_to(base, data)) continue;
        uint16_t level = recent_co2(sensor);
        if(level) {
            ppm += level;
            levels++;
        }
        if(!(data->fields & NetatmoFieldTemp) || !is_recent(sensor->last_reading)) continue;
        int32_t tenths = (int32_t)(data->temp_c * 10 + (data->temp_c < 0 ? -0.5f : 0.5f));
        if(data->kind == NetatmoKindOutdoor) {
            outdoor_tenths += tenths;
            outdoor++;
        } else {
            /* also a valve, which has the temperature of its room */
            indoor_tenths += tenths;
            indoor++;
        }
    }
    return (Averages){
        .outdoor = outdoor > 0,
        .indoor = indoor > 0,
        .outdoor_c = average_temp(outdoor_tenths, outdoor),
        .indoor_c = average_temp(indoor_tenths, indoor),
        .co2_ppm = levels ? (ppm + levels / 2) / levels : 0,
    };
}

/* --- Large digits ------------------------------------------------------- */

typedef struct {
    uint8_t top;
    uint8_t height;
    uint8_t width; /* of a digit */
    uint8_t line;
    uint8_t gap;
} Digits;

static const Digits full_digits = {.top = 7, .height = 50, .width = 25, .line = 7, .gap = 4};
/* Below a name */
static const Digits named_digits = {.top = 15, .height = 48, .width = 25, .line = 7, .gap = 4};
static const Digits large_digits = {.top = 2, .height = 42, .width = 21, .line = 6, .gap = 4};
static const Digits count_digits = {.top = 7, .height = 29, .width = 15, .line = 5, .gap = 4};
/* Beside the types of the modules */
static const Digits rooms_digits = {.top = 11, .height = 42, .width = 18, .line = 6, .gap = 4};
/* Two rows */
static const Digits upper_digits = {.top = 0, .height = 35, .width = 18, .line = 5, .gap = 4};
static const Digits lower_digits = {.top = 42, .height = 21, .width = 12, .line = 4, .gap = 3};
/* Beside those, for a less important number */
static const Digits small_digits = {.top = 46, .height = 17, .width = 10, .line = 3, .gap = 3};

static uint8_t char_width(char c, const Digits* digits) {
    if(c == '.' || c == '1') return digits->line;
    if(c == '-') return digits->width / 2 + 1;
    return digits->width;
}

static uint8_t text_width(const char* text, const Digits* digits) {
    uint8_t width = 0;
    for(const char* c = text; *c; ++c)
        width += char_width(*c, digits) + digits->gap;
    return width;
}

/* A digit of seven segments; also '-' and '.' */
static void draw_char(Canvas* canvas, uint8_t x, char c, const Digits* digits) {
    /* Bits: top, upper right, lower right, bottom, lower left, upper left, middle */
    static const uint8_t segments[] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    const uint8_t line = digits->line;
    /* The system draws a box thinner than its corners all over the screen. */
    const uint8_t radius = line < 4 ? 1 : 2;
    const uint8_t top = digits->top;
    const uint8_t width = char_width(c, digits);
    const uint8_t middle = top + (digits->height - line) / 2;
    const uint8_t bottom = top + digits->height - line;
    const uint8_t upper = middle + line - top;
    const uint8_t lower = bottom + line - middle;
    if(c == '.') {
        canvas_draw_rbox(canvas, x, bottom, line, line, radius);
        return;
    }
    uint8_t on = c == '-' ? 0x40 : c >= '0' && c <= '9' ? segments[c - '0'] : 0;
    uint8_t right = x + width - line;
    if(on & 0x01) canvas_draw_rbox(canvas, x, top, width, line, radius);
    if(on & 0x40) canvas_draw_rbox(canvas, x, middle, width, line, radius);
    if(on & 0x08) canvas_draw_rbox(canvas, x, bottom, width, line, radius);
    if(on & 0x20) canvas_draw_rbox(canvas, x, top, line, upper, radius);
    if(on & 0x02) canvas_draw_rbox(canvas, right, top, line, upper, radius);
    if(on & 0x10) canvas_draw_rbox(canvas, x, middle, line, lower, radius);
    if(on & 0x04) canvas_draw_rbox(canvas, right, middle, line, lower, radius);
}

/* In the middle of the space from x on, with free space for a unit at its right.  The digits
 * get narrower if needed.  Returns where the unit goes. */
static uint8_t draw_number(
    Canvas* canvas,
    uint8_t x,
    uint8_t space,
    uint8_t unit_width,
    const char* text,
    Digits digits) {
    while(text_width(text, &digits) + unit_width > space)
        digits.width--;
    x += (space - text_width(text, &digits) - unit_width) / 2;
    for(const char* c = text; *c; ++c) {
        draw_char(canvas, x, *c, &digits);
        x += char_width(*c, &digits) + digits.gap;
    }
    return x;
}

/* --- The screens -------------------------------------------------------- */

/* Only the numbers are large; units and names are as small as possible. */
static void draw_tiny(Canvas* canvas, uint8_t x, uint8_t y, Align align, const char* text) {
    canvas_set_custom_u8g2_font(canvas, u8g2_font_tom_thumb_4x6_tr);
    canvas_draw_str_aligned(canvas, x, y, align, AlignBottom, text);
}

/* For names: in the tiny font, N and W look like M. */
static void draw_small(Canvas* canvas, uint8_t x, uint8_t y, Align align, const char* text) {
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, x, y, align, AlignBottom, text);
}

static void format_temp(char* out, size_t size, float celsius, bool fahrenheit) {
    float temp = fahrenheit ? netatmo_fahrenheit(celsius) : celsius;
    snprintf(out, size, "%.1f", (double)temp);
}

/* NULL = not known */
static void draw_temp(
    Canvas* canvas,
    uint8_t space,
    const float* celsius,
    bool fahrenheit,
    const Digits* digits) {
    char text[12] = "--";
    if(celsius) format_temp(text, sizeof(text), *celsius, fahrenheit);
    uint8_t x = draw_number(canvas, 0, space, 10, text, *digits);
    canvas_draw_circle(canvas, x + 2, digits->top + 2, 2);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, x, digits->top + 17, fahrenheit ? "F" : "C");
}

/* White on black for a high level */
static void draw_co2(Canvas* canvas, const App* app, const Sensor* sensor) {
    char text[NETATMO_NAME_SIZE];
    const Digits* digits = &full_digits;
    if(co2_is_high(app, sensor)) {
        canvas_draw_box(canvas, 0, 0, 128, 64);
        canvas_set_color(canvas, ColorWhite);
    }
    if(sensor->co2_ppm > SAVER_NAME_PPM) {
        digits = &named_digits;
        format_device(app, sensor->data.id, text, sizeof(text));
        canvas_set_font(canvas, FontPrimary);
        canvas_draw_str_aligned(canvas, 64, 10, AlignCenter, AlignBottom, text);
    }
    snprintf(text, sizeof(text), "%u", sensor->co2_ppm);
    uint8_t x = draw_number(canvas, 2, 126, 20, text, *digits);
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, x, digits->top + 7, "CO2");
    canvas_draw_str(canvas, x, digits->top + 17, "ppm");
}

/* 7x9 water drop for the humidity; XBM: the leftmost pixel is in the lowest bit */
const uint8_t water_drop[] = {0x08, 0x08, 0x1c, 0x1c, 0x3e, 0x7f, 0x7d, 0x3a, 0x1c};

static void draw_humidity(Canvas* canvas, uint8_t x, uint8_t space, uint8_t percent) {
    char text[8];
    snprintf(text, sizeof(text), "%u", percent);
    uint8_t width = text_width(text, &lower_digits) + 5;
    x += (space - 10 - width) / 2;
    canvas_draw_xbm(canvas, x, 48, 7, 9, water_drop);
    x = draw_number(canvas, x + 10, width, 5, text, lower_digits);
    draw_tiny(canvas, x, 63, AlignLeft, "%");
}

/* 0 = not known */
static void
    draw_small_co2(Canvas* canvas, uint8_t x, uint8_t space, uint16_t ppm, const Digits* digits) {
    char text[8] = "--";
    if(ppm) snprintf(text, sizeof(text), "%u", ppm);
    x = draw_number(canvas, x, space, 12, text, *digits);
    draw_tiny(canvas, x, digits->top + 7, AlignLeft, "CO2");
    draw_tiny(canvas, x, 63, AlignLeft, "ppm");
}

/* Temperature, and below it humidity and CO2 */
static void draw_climate(Canvas* canvas, const Sensor* sensor, bool fahrenheit) {
    draw_temp(canvas, 128, &sensor->data.temp_c, fahrenheit, &upper_digits);
    if(sensor->data.kind != NetatmoKindIndoor) {
        draw_humidity(canvas, 0, 128, sensor->data.humidity);
        return;
    }
    draw_humidity(canvas, 0, 53, sensor->data.humidity);
    draw_small_co2(canvas, 55, 73, recent_co2(sensor), &lower_digits);
}

/* Temperature of the room, and below it the target */
static void draw_valve(Canvas* canvas, const NetatmoReading* data, bool fahrenheit) {
    char text[12];
    draw_temp(canvas, 128, &data->temp_c, fahrenheit, &upper_digits);
    format_temp(text, sizeof(text), data->valve.target * 0.1f, fahrenheit);
    draw_small(canvas, 6, 61, AlignLeft, "target");
    uint8_t x = draw_number(canvas, 38, 88, 5, text, lower_digits);
    canvas_draw_circle(canvas, x + 1, lower_digits.top + 1, 1);
}

static void draw_wind(Canvas* canvas, const NetatmoReading* data) {
    char text[12];
    snprintf(text, sizeof(text), "%.1f", (double)data->wind_kmh);
    draw_number(canvas, 0, 88, 0, text, large_digits);
    draw_tiny(canvas, 42, 57, AlignCenter, "km/h");
    /* As on the detail page: the arrow points where the wind blows to, the text says
     * where it comes from. */
    draw_wind_rose(canvas, 107, 23, 19, (int32_t)data->wind_dir_deg + 180);
    draw_small(canvas, 107, 57, AlignCenter, wind_dir_cardinal(data->wind_dir_deg));
}

/* 7x14, 10x14 and 15x12, for what the modules measure */
static const uint8_t thermometer[] =
    {0x1c, 0x22, 0x22, 0x2a, 0x2a, 0x2a, 0x2a, 0x2a, 0x5d, 0x5d, 0x5d, 0x41, 0x22, 0x1c};
static const uint8_t large_drop[] = {0x30, 0x00, 0x30, 0x00, 0x78, 0x00, 0x78, 0x00, 0xfc, 0x00,
                                     0xfc, 0x00, 0xfe, 0x01, 0xfe, 0x01, 0xff, 0x03, 0xfd, 0x03,
                                     0xf9, 0x03, 0xf3, 0x03, 0xfe, 0x01, 0xfc, 0x00};
static const uint8_t wind_symbol[] = {0xc0, 0x01, 0x20, 0x02, 0x00, 0x02, 0xff, 0x19,
                                      0x00, 0x24, 0x00, 0x20, 0xff, 0x1f, 0x00, 0x00,
                                      0xff, 0x00, 0x00, 0x01, 0x20, 0x01, 0xc0, 0x00};

/* How many modules of each type */
static void
    draw_types(Canvas* canvas, const ModuleTypes* types, uint8_t x, uint8_t y, uint8_t step) {
    const struct {
        uint8_t count;
        const char* name;
    } lines[] = {
        {types->outdoor, "outdoor"},
        {types->indoor, "indoor"},
        {types->wind, "wind"},
        {types->valve, "valve"},
        {types->thermostat, "therm."},
        {types->other, "unknown"},
    };
    char text[8];
    for(uint8_t i = 0; i < COUNT_OF(lines); ++i) {
        if(!lines[i].count) continue;
        canvas_set_font(canvas, FontPrimary);
        snprintf(text, sizeof(text), "%u", lines[i].count);
        canvas_draw_str(canvas, x, y, text);
        draw_small(canvas, x + 8, y, AlignLeft, lines[i].name);
        y += step;
    }
}

/* Number of modules of a base station, their types, and what they measure */
static void draw_base_modules(Canvas* canvas, const App* app, const NetatmoReading* base) {
    const ModuleTypes types = linked_types(app, base);
    char text[8];
    snprintf(text, sizeof(text), "%u", base->link_count);
    draw_number(canvas, 0, 56, 0, text, count_digits);
    draw_types(canvas, &types, 66, 12, 11);
    /* The symbols, centred: each one is followed by a gap. */
    const uint8_t gap = 12;
    bool climate = types.outdoor || types.indoor;
    bool heating = !climate && types.valve;
    canvas_set_font(canvas, FontPrimary);
    uint8_t co2_width = canvas_string_width(canvas, "CO2");
    uint8_t width = (climate ? 7 + gap + 10 + gap : 0) + (heating ? 7 + gap : 0) +
                    (types.indoor ? co2_width + gap : 0) + (types.wind ? 15 + gap : 0);
    if(!width) return;
    uint8_t x = (128 + gap - width) / 2;
    if(climate || heating) {
        canvas_draw_xbm(canvas, x, 49, 7, 14, thermometer);
        x += 7 + gap;
    }
    if(climate) {
        canvas_draw_xbm(canvas, x, 49, 10, 14, large_drop);
        x += 10 + gap;
    }
    if(types.indoor) {
        canvas_draw_str(canvas, x, 61, "CO2");
        x += co2_width + gap;
    }
    if(types.wind) canvas_draw_xbm(canvas, x, 50, 15, 12, wind_symbol);
}

/* 9x10, for the average of the rooms */
static const uint8_t house[] = {0x10, 0x00, 0x28, 0x00, 0x44, 0x00, 0x82, 0x00, 0x01, 0x01,
                                0x82, 0x00, 0x82, 0x00, 0x82, 0x00, 0x82, 0x00, 0xfe, 0x00};

/* Average outdoor temperature beside the list of modules, and below them the averages of the
 * indoor ones.  Without any value only the modules. */
static void draw_base_values(Canvas* canvas, const App* app, const NetatmoReading* base) {
    const Averages values = averages(app, base);
    if(!values.outdoor && !values.indoor) {
        draw_base_modules(canvas, app, base);
        return;
    }
    const ModuleTypes types = linked_types(app, base);
    if(types.valve && !types.outdoor) {
        /* A heating system: the average of its rooms */
        draw_temp(canvas, 80, &values.indoor_c, app->fahrenheit, &rooms_digits);
        draw_types(canvas, &types, 82, 24, 11);
        return;
    }
    const float* outdoor = values.outdoor ? &values.outdoor_c : NULL;
    draw_temp(canvas, 80, outdoor, app->fahrenheit, &upper_digits);
    draw_types(canvas, &types, 82, 8, 9);
    if(!values.indoor) return;

    char text[12];
    uint8_t space = 128;
    if(values.co2_ppm) {
        /* No more than it needs, which leaves the temperature the rest */
        snprintf(text, sizeof(text), "%u", values.co2_ppm);
        uint8_t co2_width = text_width(text, &small_digits) + 12;
        space -= co2_width;
        draw_small_co2(canvas, space, co2_width, values.co2_ppm, &small_digits);
        space -= 2;
    }
    format_temp(text, sizeof(text), values.indoor_c, app->fahrenheit);
    uint8_t width = MIN(text_width(text, &lower_digits) + 5, space - 11);
    uint8_t x = (space - 11 - width) / 2;
    /* At the bottom: in the middle it could be taken for a minus sign. */
    canvas_draw_xbm(canvas, x, 53, 9, 10, house);
    x = draw_number(canvas, x + 11, width, 5, text, lower_digits);
    canvas_draw_circle(canvas, x + 1, lower_digits.top + 1, 1);
}

/* A mains plug, 30 x 44 */
static void draw_plug(Canvas* canvas, uint8_t x, uint8_t y) {
    canvas_draw_rbox(canvas, x + 6, y, 5, 14, 1);
    canvas_draw_rbox(canvas, x + 19, y, 5, 14, 1);
    canvas_draw_box(canvas, x, y + 12, 30, 5);
    canvas_draw_rbox(canvas, x + 3, y + 12, 24, 18, 5);
    canvas_draw_box(canvas, x + 10, y + 28, 10, 6);
    canvas_draw_box(canvas, x + 13, y + 34, 4, 10);
}

static void draw_base_state(Canvas* canvas, const NetatmoReading* base) {
    char text[8];
    draw_plug(canvas, 16, 2);
    snprintf(text, sizeof(text), "%u", base->link_count);
    draw_number(canvas, 66, 62, 0, text, large_digits);
    draw_small(canvas, 96, 57, AlignCenter, base->link_count == 1 ? "module" : "modules");
}

/* Battery with four bars, and the link to the base station with three */
static void draw_module(Canvas* canvas, const NetatmoReading* data) {
    char text[16];
    bool percent = netatmo_battery_percent_known(data);
    uint8_t level = percent ? netatmo_battery_level(data) : 0;
    canvas_draw_rframe(canvas, 1, 2, 58, 31, 3);
    canvas_draw_rframe(canvas, 2, 3, 56, 29, 2);
    canvas_draw_box(canvas, 59, 11, 4, 13);
    for(uint8_t i = 0; i < level; ++i)
        canvas_draw_box(canvas, 5 + i * 13, 6, 11, 23);
    if(!percent) { /* only the voltage */
        canvas_set_font(canvas, FontPrimary);
        canvas_draw_str_aligned(canvas, 30, 21, AlignCenter, AlignBottom, "?");
    }
    snprintf(text, sizeof(text), "%u.%02u", data->battery_mv / 1000, data->battery_mv % 1000 / 10);
    uint8_t x = draw_number(canvas, 1, 62, 4, text, lower_digits);
    draw_tiny(canvas, x, 63, AlignLeft, "V");

    bool known = (data->fields & NetatmoFieldLink) && data->link_db > NETATMO_NO_SIGNAL;
    uint8_t link = known ? netatmo_link_level(data->link_db) : 0;
    for(uint8_t i = 0; i < NETATMO_LINK_FULL; ++i) {
        uint8_t height = 11 + i * 10;
        x = 78 + i * 15;
        if(i < link) {
            canvas_draw_box(canvas, x, 33 - height, 11, height);
        } else {
            canvas_draw_frame(canvas, x, 33 - height, 11, height);
        }
    }
    snprintf(text, sizeof(text), "--");
    if(known) snprintf(text, sizeof(text), "%d", data->link_db);
    x = draw_number(canvas, 69, 59, 8, text, lower_digits);
    draw_tiny(canvas, x, 63, AlignLeft, "dB");
}

static void saver_draw(Canvas* canvas, void* context) {
    App* app = context;
    canvas_clear(canvas);
    canvas_set_color(canvas, ColorBlack);

    furi_mutex_acquire(app->mutex, FuriWaitForever);
    const ListReading screen = saver_screen(app);
    /* Without a device, saver_update() is about to hide the screensaver. */
    const Sensor* sensor =
        screen == ListReadingSignal || screen == ListReadingModule ? shown_sensor(app) : NULL;
    const NetatmoReading* base = sensor && sensor->data.kind == NetatmoKindBase ? &sensor->data :
                                                                                  NULL;
    const Sensor* highest = NULL;
    if(app->detail_shown && !base) {
        /* No alert of another module here */
        if(sensor && recent_co2(sensor)) highest = sensor;
    } else {
        highest = highest_co2(app, screen == ListReadingSignal ? base : NULL);
    }
    bool high = highest && co2_is_high(app, highest);
    if(screen == ListReadingCo2 || (high && furi_get_tick() / SAVER_ALERT_MS % 2)) {
        if(highest) draw_co2(canvas, app, highest);
    } else if(screen == ListReadingValue) {
        const Averages values = averages(app, NULL);
        const float* temp = values.outdoor ? &values.outdoor_c :
                            values.indoor  ? &values.indoor_c :
                                             NULL;
        if(temp) draw_temp(canvas, 128, temp, app->fahrenheit, &full_digits);
    } else if(!sensor) {
    } else if(screen == ListReadingModule) {
        if(base) {
            draw_base_state(canvas, base);
        } else {
            draw_module(canvas, &sensor->data);
        }
    } else if(base) {
        draw_base_values(canvas, app, base);
    } else if(sensor->data.kind == NetatmoKindWind) {
        draw_wind(canvas, &sensor->data);
    } else if(sensor->data.kind == NetatmoKindValve) {
        draw_valve(canvas, &sensor->data, app->fahrenheit);
    } else {
        draw_climate(canvas, sensor, app->fahrenheit);
    }
    furi_mutex_release(app->mutex);
}

/* --- When to show it ---------------------------------------------------- */

/* Any key only ends the screensaver.  The rest of this key press comes here as well, as
 * the system sends it to where it began, so the screen below does not react. */
static void saver_input(InputEvent* event, void* context) {
    App* app = context;
    if(event->type != InputTypePress) return;
    app->last_input = furi_get_tick();
    view_dispatcher_send_custom_event(app->dispatcher, EVENT_WAKE);
}

/* Sees the keys of all screens. */
static void input_seen(const void* message, void* context) {
    UNUSED(message);
    ((App*)context)->last_input = furi_get_tick();
}

/* Called regularly: shows the screensaver when it is time, and hides it.  It only starts
 * from the list or the detail page, and only while there is something to show. */
void saver_update(App* app) {
    uint32_t last = app->last_input; /* first: it can change meanwhile */
    uint32_t idle = furi_get_tick() - last;
    uint32_t after = furi_ms_to_ticks(saver_seconds[app->saver_index] * 1000);
    const ListReading screen = saver_screen(app);
    bool show = (app->list_shown || app->detail_shown) && after && idle >= after;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    if(!show) {
        app->saver_id = 0; /* the next time it starts with the nearest device */
        app->saver_usual_id = 0;
    } else if(screen == ListReadingCo2) {
        show = highest_co2(app, NULL) != NULL;
    } else if(screen == ListReadingValue) {
        const Averages values = averages(app, NULL);
        show = values.outdoor || values.indoor;
    } else {
        const Sensor* sensor = shown_sensor(app);
        show = sensor != NULL;
        /* Between two devices about as near, the list helps more to locate one. */
        if(show && !app->saver_shown && app->list_shown && screen == ListReadingSignal) {
            show = nearest_is_clear(app, sensor);
        }
    }
    furi_mutex_release(app->mutex);
    if(show == app->saver_shown) return;
    app->saver_shown = show;
    view_port_enabled_set(app->saver, show);
}

/* It lies above the list, which stays as it is. */
void saver_start(App* app) {
    app->last_input = furi_get_tick();
    app->saver = view_port_alloc();
    view_port_draw_callback_set(app->saver, saver_draw, app);
    view_port_input_callback_set(app->saver, saver_input, app);
    view_port_enabled_set(app->saver, false);
    gui_add_view_port(app->gui, app->saver, GuiLayerFullscreen);
    app->input_events = furi_record_open(RECORD_INPUT_EVENTS);
    app->input_subscription = furi_pubsub_subscribe(app->input_events, input_seen, app);
}

void saver_stop(App* app) {
    furi_pubsub_unsubscribe(app->input_events, app->input_subscription);
    furi_record_close(RECORD_INPUT_EVENTS);
    gui_remove_view_port(app->gui, app->saver);
    view_port_free(app->saver);
}
