/* Device list and detail page. */
#include "app.h"

/*
 * ViewDispatcher/View passes the view *model* to draw callbacks (input
 * callbacks get view context instead).  The model is therefore a pointer slot
 * holding the App instance; reading the view context in a draw callback would
 * interpret one byte of heap as the whole app state.
 */
App* app_from_model(void* context) {
    return *(App**)context;
}

void refresh_view(View* view) {
    with_view_model(view, App * *model, { UNUSED(model); }, true);
}

static void format_age(uint32_t ticks, char* out, size_t size) {
    uint32_t age_s = ticks / 1000;
    if(age_s < 60) {
        snprintf(out, size, "%lus", (unsigned long)age_s);
    } else if(age_s < 3600) {
        snprintf(out, size, "%lum", (unsigned long)(age_s / 60));
    } else {
        snprintf(out, size, "%luh", (unsigned long)(age_s / 3600));
    }
}

/* As much of the text as fits into the width */
void draw_fitted(Canvas* canvas, uint8_t x, uint8_t y, uint8_t width, const char* text) {
    char part[32];
    snprintf(part, sizeof(part), "%s", text);
    size_t length = strlen(part);
    while(length && canvas_string_width(canvas, part) > width)
        part[--length] = '\0';
    canvas_draw_str(canvas, x, y, part);
}

static void draw_tiny(Canvas* canvas, uint8_t x, uint8_t y, const char* text);

static char kind_char(NetatmoKind kind) {
    switch(kind) {
    case NetatmoKindOutdoor:
        return 'O';
    case NetatmoKindIndoor:
        return 'I';
    case NetatmoKindWind:
        return 'W';
    case NetatmoKindRain:
        return 'R';
    case NetatmoKindBase:
        return 'B';
    case NetatmoKindValve:
        return 'V';
    case NetatmoKindThermostat:
        return 'T';
    case NetatmoKindOther:
        return '?';
    default:
        return 'M';
    }
}

static void format_temp(const NetatmoReading* data, bool fahrenheit, char* out, size_t size) {
    float value = fahrenheit ? netatmo_fahrenheit(data->temp_c) : data->temp_c;
    snprintf(out, size, "%.1f%c", (double)value, fahrenheit ? 'F' : 'C');
}

/* Without the unit */
static void format_tenths(int16_t celsius, bool fahrenheit, char* out, size_t size) {
    float value = celsius * 0.1f;
    snprintf(out, size, "%.1f", (double)(fahrenheit ? netatmo_fahrenheit(value) : value));
}

static void format_temp_hum(const NetatmoReading* data, bool fahrenheit, char* out, size_t size) {
    char temp[10];
    char hum[8] = "--%";
    if(data->fields & NetatmoFieldTemp) {
        format_temp(data, fahrenheit, temp, sizeof(temp));
    } else {
        snprintf(temp, sizeof(temp), "--.-%c", fahrenheit ? 'F' : 'C');
    }
    if(data->fields & NetatmoFieldHumidity) {
        snprintf(hum, sizeof(hum), "%u%%", data->humidity);
    }
    snprintf(out, size, "%s %s", temp, hum);
}

const char* wind_dir_cardinal(float deg) {
    static const char* const dirs[16] = {
        "N",
        "NNE",
        "NE",
        "ENE",
        "E",
        "ESE",
        "SE",
        "SSE",
        "S",
        "SSW",
        "SW",
        "WSW",
        "W",
        "WNW",
        "NW",
        "NNW",
    };
    int32_t d = ((int32_t)(deg + 0.5f)) % 360;
    if(d < 0) d += 360;
    return dirs[((d * 2 + 22) / 45) % 16];
}

static void
    format_list_value(const Sensor* sensor, uint8_t mode, bool fahrenheit, char* out, size_t size) {
    const NetatmoReading* data = &sensor->data;

    switch(mode) {
    case ListReadingCo2:
        if(sensor->co2_ppm) {
            snprintf(out, size, "%uppm", sensor->co2_ppm);
        } else if(data->fields & NetatmoFieldCo2) {
            snprintf(out, size, "raw %lu", (unsigned long)data->co2_raw);
        } else {
            snprintf(out, size, "--");
        }
        break;
    case ListReadingModule:
        /* Icons instead, see draw_module_state() */
        snprintf(out, size, data->fields & (NetatmoFieldBattery | NetatmoFieldLink) ? "" : "--");
        break;
    case ListReadingSignal:
        /* dBm, see draw_main() */
        snprintf(out, size, "--");
        if(in_reach(NULL, sensor)) snprintf(out, size, "%d", sensor->rssi);
        break;
    default:
        if(data->kind == NetatmoKindOutdoor || data->kind == NetatmoKindIndoor) {
            format_temp_hum(data, fahrenheit, out, size);
        } else if(data->fields & NetatmoFieldWind) {
            snprintf(
                out,
                size,
                "%.0fkm/h %s",
                (double)data->wind_kmh,
                wind_dir_cardinal(data->wind_dir_deg));
        } else if(data->kind == NetatmoKindValve) {
            format_temp(
                data, fahrenheit, out, size); /* the target is added in draw_sensor_row() */
        } else if(data->kind == NetatmoKindThermostat) {
            char target[10];
            format_tenths(data->valve.target, fahrenheit, target, sizeof(target));
            snprintf(out, size, "to %s%c", target, fahrenheit ? 'F' : 'C');
        } else if(data->kind == NetatmoKindBase && sensor->system == NetatmoSystemHeating) {
            snprintf(out, size, "%u heating", data->link_count);
        } else if(data->kind == NetatmoKindBase) {
            snprintf(out, size, "%u module%s", data->link_count, data->link_count == 1 ? "" : "s");
        } else if(data->kind == NetatmoKindRain) {
            snprintf(out, size, "%u tips?", data->rain_count);
        } else if(data->kind == NetatmoKindOther) {
            snprintf(out, size, "%u bytes", data->raw[0]);
        } else {
            snprintf(out, size, "waiting");
        }
        break;
    }
}

/* Text in FontKeyboard on a box in the current colour, for a high CO2 level. */
static void draw_inverse(Canvas* canvas, uint8_t x, uint8_t y, const char* text, Color box) {
    canvas_set_color(canvas, box);
    canvas_draw_box(canvas, x - 1, y - 8, strlen(text) * 6 + 1, 10);
    canvas_set_color(canvas, box == ColorBlack ? ColorWhite : ColorBlack);
    canvas_draw_str(canvas, x, y, text);
    canvas_set_color(canvas, box);
}

/* XBM: one byte per row, leftmost pixel in the lowest bit */
static const uint8_t envelope[] = {0x7F, 0x63, 0x55, 0x49, 0x41, 0x7F}; /* 7x6 */
static const uint8_t heartbeat[] = {0x04, 0x04, 0x4B, 0x28, 0x10}; /* 7x5 */
static const uint8_t heartbeat_peak[] = {0x02, 0x02, 0x05}; /* 3x3 */
/* 6 x 6: the value is old */
static const uint8_t small_clock[] = {0x1e, 0x25, 0x25, 0x2d, 0x21, 0x1e};
/* 7x7: a module and its base do not always hear each other */
static const uint8_t warning_sign[] = {0x08, 0x1c, 0x14, 0x36, 0x3e, 0x77, 0x7f};
/* 8x8: listens to the device */
static const uint8_t dish[] = {0x61, 0x61, 0x13, 0x07, 0x0f, 0x7e, 0x3c, 0x1e};
/* 13x7 and 7x9: the two kinds of systems */
static const uint8_t weather_icon[] =
    {0xe0, 0x00, 0x18, 0x01, 0x04, 0x06, 0x06, 0x08, 0x01, 0x10, 0x01, 0x10, 0xfe, 0x0f};
static const uint8_t fire_icon[] = {0x04, 0x0c, 0x1c, 0x1e, 0x3e, 0x7b, 0x71, 0x31, 0x1e};
/* 9x9: the types of modules */
static const uint8_t sun_icon[] = {
    0x10,
    0x00,
    0x82,
    0x00,
    0x38,
    0x00,
    0x44,
    0x00,
    0x45,
    0x01,
    0x44,
    0x00,
    0x38,
    0x00,
    0x82,
    0x00,
    0x10,
    0x00};
static const uint8_t house_icon[] = {
    0x10,
    0x00,
    0x28,
    0x00,
    0x44,
    0x00,
    0x82,
    0x00,
    0x01,
    0x01,
    0x82,
    0x00,
    0x82,
    0x00,
    0x82,
    0x00,
    0xfe,
    0x00};
static const uint8_t wind_icon[] = {
    0x30,
    0x00,
    0x40,
    0x00,
    0x3f,
    0x00,
    0x00,
    0x00,
    0xff,
    0x00,
    0x00,
    0x01,
    0x9f,
    0x00,
    0x20,
    0x00,
    0x18,
    0x00};
static const uint8_t rain_icon[] = {
    0x38,
    0x00,
    0x46,
    0x00,
    0x81,
    0x00,
    0x01,
    0x01,
    0xfe,
    0x00,
    0x00,
    0x00,
    0x24,
    0x01,
    0x92,
    0x00,
    0x00,
    0x00};
static const uint8_t radiator_icon[] = {
    0xff,
    0x01,
    0x55,
    0x01,
    0x55,
    0x01,
    0x55,
    0x01,
    0x55,
    0x01,
    0x55,
    0x01,
    0xff,
    0x01,
    0x82,
    0x00,
    0x82,
    0x00};
static const uint8_t thermometer_icon[] = {
    0x38,
    0x00,
    0x28,
    0x00,
    0x28,
    0x00,
    0x38,
    0x00,
    0x38,
    0x00,
    0x7c,
    0x00,
    0x7c,
    0x00,
    0x7c,
    0x00,
    0x38,
    0x00};
static const uint8_t unknown_icon[] = {
    0x3c,
    0x00,
    0x66,
    0x00,
    0x60,
    0x00,
    0x30,
    0x00,
    0x18,
    0x00,
    0x18,
    0x00,
    0x00,
    0x00,
    0x18,
    0x00,
    0x18,
    0x00};
/* 5x7 */
static const uint8_t small_drop[] = {0x04, 0x04, 0x0e, 0x0a, 0x11, 0x11, 0x0e};
static const uint8_t small_percent[] = {0x05, 0x04, 0x02, 0x01, 0x05}; /* 3x5 */

/* 14x7: an outline with up to four bars */
void draw_battery(Canvas* canvas, uint8_t x, uint8_t y, uint8_t level) {
    canvas_draw_frame(canvas, x, y, 13, 7);
    canvas_draw_line(canvas, x + 13, y + 2, x + 13, y + 4);
    for(uint8_t i = 0; i < level; ++i) {
        canvas_draw_box(canvas, x + 1 + i * 3, y + 1, 2, 5);
    }
}

/* 11x7 wireless symbol: a dot and two arcs.  Missing ones are only dotted. */
static void draw_link(Canvas* canvas, uint8_t x, uint8_t y, uint8_t level) {
    static const uint16_t parts[NETATMO_LINK_FULL][7] = {
        {0, 0, 0, 0, 0x070, 0x070, 0x020},
        {0, 0, 0x0F8, 0x104, 0, 0, 0},
        {0x1FC, 0x202, 0x401, 0, 0, 0, 0},
    };
    for(uint8_t part = 0; part < NETATMO_LINK_FULL; ++part) {
        for(uint8_t row = 0; row < 7; ++row) {
            for(uint8_t col = 0; col < 11; ++col) {
                if(!(parts[part][row] & (1u << col))) continue;
                if(part < level || (row % 2 == 0 && col % 2 == part % 2)) {
                    canvas_draw_dot(canvas, x + col, y + row);
                }
            }
        }
    }
}

/* Seen from a module: down is what it receives from its base, up what it sends to it. */
void draw_direction(Canvas* canvas, uint8_t x, uint8_t text_y, bool to_base) {
    static const uint8_t down[] = {0x04, 0x04, 0x04, 0x04, 0x1f, 0x0e, 0x04};
    static const uint8_t up[] = {0x04, 0x0e, 0x1f, 0x04, 0x04, 0x04, 0x04};
    canvas_draw_xbm(canvas, x, text_y - 7, 5, 7, to_base ? up : down);
}

static void draw_module_state(Canvas* canvas, const Sensor* sensor, uint8_t text_y) {
    const NetatmoReading* data = &sensor->data;
    if((data->fields & NetatmoFieldBattery) && netatmo_battery_percent_known(data)) {
        draw_battery(canvas, 106, text_y - 7, netatmo_battery_level(data));
    } else if(data->fields & NetatmoFieldBattery) {
        char text[8];
        snprintf(text, sizeof(text), "%.1fV", (double)(data->battery_mv * 0.001f));
        draw_tiny(canvas, 105, text_y - 1, text);
    }
    /* Which direction has a problem: base to module, module to base, or both */
    bool to_module = module_missed_polls(sensor);
    bool to_base = missed_percent(sensor);
    if(to_module || to_base) {
        canvas_draw_xbm(canvas, 67, text_y - 7, 7, 7, warning_sign);
        if(to_module) draw_direction(canvas, 76, text_y, false);
        if(to_base) draw_direction(canvas, 83, text_y, true);
    }
    if(data->fields & NetatmoFieldLink) {
        draw_link(canvas, 92, text_y - 7, netatmo_link_level(data->link_db));
    }
}

/* The longer, the nearer: from -100 dBm, hardly received, to -30 dBm.  Right next to a
 * device, -24 to -36 dBm were measured.  Empty for a device that is out of reach. */
static void draw_signal_bar(Canvas* canvas, uint8_t x, uint8_t text_y, const Sensor* sensor) {
    const int width = 31;
    int length = (sensor->rssi + 100) * width / 70;
    if(length < 1) length = 1;
    if(length > width) length = width;
    canvas_draw_frame(canvas, x, text_y - 7, width + 2, 7);
    if(in_reach(NULL, sensor)) canvas_draw_box(canvas, x + 1, text_y - 6, length, 5);
}

/* 7x7 crosshair for the nearest device, a small one of that on the screensavers */
static const uint8_t small_crosshair[] = {0x08, 0x1c, 0x22, 0x6b, 0x22, 0x1c, 0x08};

static void draw_sensor_row(
    Canvas* canvas,
    const Sensor* sensor,
    const char* name, /* NULL without one */
    uint8_t text_y,
    bool selected,
    uint8_t reading_mode,
    bool fahrenheit,
    bool inverse,
    bool nearest,
    bool scrollbar) {
    const uint8_t right = scrollbar ? 126 : 128; /* where the row ends */
    char value[24];
    char id[10];

    format_list_value(sensor, reading_mode, fahrenheit, value, sizeof(value));
    int pad = 11 - (int)strlen(value); /* free character cells before the value */
    if(pad < 0) pad = 0;
    snprintf(
        id, sizeof(id), "%c%08lX", kind_char(sensor->data.kind), (unsigned long)sensor->data.id);

    if(selected) {
        canvas_set_color(canvas, ColorBlack);
        canvas_draw_rbox(canvas, 0, text_y - 8, right, 9, 2);
        canvas_set_color(canvas, ColorWhite);
    }

    if(name) {
        canvas_set_font(canvas, FontSecondary); /* narrower */
        draw_fitted(canvas, 2, text_y, 53, name);
        canvas_set_font(canvas, FontKeyboard);
    } else {
        canvas_draw_str(canvas, 2, text_y, id);
    }

    bool old = sensor_age(sensor) > RECENT_MS;
    if(reading_mode == ListReadingCo2 && (sensor->data.fields & NetatmoFieldCo2)) {
        old = !co2_is_recent(sensor);
    } else if(reading_mode == ListReadingSignal) {
        old = !is_recent(sensor->last_seen);
    }

    /* The value ends at the right edge, 6 pixels per character.  A smaller
     * percent sign than the font's leaves 3 more pixels on the left. */
    uint8_t value_x = 56 + pad * 6;
    uint8_t clock_gap = old && pad ? 129 - right : 0;
    value_x -= clock_gap;
    if(reading_mode == ListReadingValue && sensor->data.kind == NetatmoKindValve) {
        /* The room in the column of the other temperatures, then the target in small digits */
        char target[12] = ">";
        format_tenths(sensor->data.valve.target, fahrenheit, target + 1, sizeof(target) - 1);
        value_x = 101 - strlen(value) * 6 - clock_gap;
        draw_tiny(canvas, 103 - clock_gap, text_y - 1, target);
    }
    if(reading_mode == ListReadingSignal) {
        /* Smaller, and leaves room for the bar and the crosshair */
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(
            canvas, scrollbar ? 118 : 119, text_y, AlignRight, AlignBottom, value);
        canvas_set_font(canvas, FontKeyboard);
        value[0] = '\0';
    }
    size_t length = strlen(value);
    bool percent = length && value[length - 1] == '%';
    if(percent) {
        value[length - 1] = '\0';
        value_x += 3;
        canvas_draw_xbm(canvas, 119 - clock_gap, text_y - 5, 3, 5, small_percent);
    }
    /* If the symbols below still need room, move the first part of the value
     * into the space before the second one. */
    char* space = (pad == 0 || (pad == 1 && !percent)) ? strrchr(value, ' ') : NULL;
    if(space) {
        canvas_draw_str(canvas, value_x + (space + 1 - value) * 6, text_y, space + 1);
        *space = '\0';
        value_x += pad ? 2 : (percent ? 5 : 4);
    }
    if(inverse) {
        draw_inverse(canvas, value_x, text_y, value, selected ? ColorWhite : ColorBlack);
    } else {
        canvas_draw_str(canvas, value_x, text_y, value);
    }
    if(reading_mode == ListReadingModule) draw_module_state(canvas, sensor, text_y);

    /* Just received: an envelope after a long frame, a heartbeat after any
     * other, right after the ID and centred on the text height.  Next to a wind
     * value of 11 characters, such as "100km/h NNE", only a peak fits. */
    uint32_t now = furi_get_tick();
    bool heard_long = sensor->last_long && now - sensor->last_long < HEARD_LONG_MS;
    bool room = pad || percent;
    if(heard_long && room) {
        canvas_draw_xbm(canvas, 56, text_y - 7, 7, 6, envelope);
    } else if(heard_long || now - sensor->last_seen < HEARD_MS) {
        if(room) {
            canvas_draw_xbm(canvas, 56, text_y - 6, 7, 5, heartbeat);
        } else {
            canvas_draw_xbm(canvas, 56, text_y - 5, 3, 3, heartbeat_peak);
        }
    }

    if(reading_mode == ListReadingSignal && !old) {
        draw_signal_bar(canvas, 64, text_y, sensor);
    }
    if(old) {
        canvas_draw_xbm(canvas, right - 6, text_y - 6, 6, 6, small_clock);
    } else if(nearest) {
        canvas_draw_xbm(canvas, right - 7, text_y - 7, 7, 7, small_crosshair);
    }

    if(selected) {
        canvas_set_color(canvas, ColorBlack);
    }
}

/* Up to five lines at the bottom to choose from */
void draw_options(Canvas* canvas, const char* const* options, uint8_t count, uint8_t selected) {
    const uint8_t rows = MIN(count, 5);
    const uint8_t first = selected < rows ? 0 : selected - rows + 1;
    for(uint8_t i = first; i < first + rows; ++i) {
        uint8_t y = (rows > 3 ? 72 - rows * 10 : 42) + (i - first) * 10;
        if(i == selected) {
            canvas_draw_rbox(canvas, 0, y - 8, 128, 10, 2);
            canvas_set_color(canvas, ColorWhite);
        }
        canvas_draw_str(canvas, 6, y, options[i]);
        /* There are more above or below. */
        for(uint8_t n = 0; n < 3; ++n) {
            if(i == first && first > 0)
                canvas_draw_line(canvas, 121 - n, y - 5 + n, 121 + n, y - 5 + n);
            if(i == first + rows - 1 && i + 1 < count)
                canvas_draw_line(canvas, 121 - n, y - 2 - n, 121 + n, y - 2 - n);
        }
        canvas_set_color(canvas, ColorBlack);
    }
}

#define LIST_ROWS     5
#define LIST_ROW_STEP 9

/* One pixel wide at the right edge, while the list is scrolled down */
static void draw_scrollbar(Canvas* canvas, uint8_t first, uint8_t count) {
    const uint8_t top = 11;
    const uint8_t height = LIST_ROWS * LIST_ROW_STEP;
    const uint8_t length = height * LIST_ROWS / count;
    const uint8_t y = top + (height - length) * first / (count - LIST_ROWS);
    for(uint8_t i = 0; i < height; i += 3)
        canvas_draw_dot(canvas, 127, top + i);
    canvas_draw_line(canvas, 127, y, 127, y + length - 1);
}

/* Number after a 5x5 icon.  Returns where the next one starts. */
static uint8_t draw_count(Canvas* canvas, uint8_t x, const uint8_t* icon, uint32_t number) {
    char text[12];
    snprintf(text, sizeof(text), "%lu", (unsigned long)number);
    canvas_draw_xbm(canvas, x, 59, 5, 5, icon);
    draw_tiny(canvas, x + 7, 64, text);
    return x + 7 + strlen(text) * 4 + 5;
}

/* The bottom of all list screens: frequency, received frames, saved rows, and rows that
 * could not be saved yet.  The caller holds the mutex. */
static void draw_status_bar(Canvas* canvas, const App* app, bool more) {
    static const uint8_t received[] = {0x04, 0x04, 0x15, 0x0e, 0x04}; /* arrow down */
    static const uint8_t saved[] = {0x0f, 0x11, 0x1f, 0x11, 0x1f}; /* SD card */
    static const uint8_t not_saved[] = {0x04, 0x04, 0x04, 0x00, 0x04}; /* ! */
    canvas_draw_line(canvas, 0, 57, 127, 57);
    draw_tiny(canvas, 2, 64, app->region_us ? "916 MHz" : "869 MHz");
    /* Fixed places while the numbers fit: up to six and five digits */
    uint8_t x = draw_count(canvas, 42, received, app->frames_total);
    x = draw_count(canvas, MAX(x, 84), saved, app->csv_rows);
    if(app->csv_waiting_count && furi_get_tick() - app->csv_waiting[0].tick > CSV_LATE_MS) {
        draw_count(canvas, x, not_saved, app->csv_waiting_count);
    }
    /* There are more rows below. */
    for(uint8_t i = 0; more && i < 3; ++i)
        canvas_draw_line(canvas, 118 - i, 62 - i, 118 + i, 62 - i);
    if(app->blink_on) canvas_draw_disc(canvas, 125, 61, 2);
}

void draw_main(Canvas* canvas, void* context) {
    App* app = app_from_model(context);
    uint8_t count;
    uint8_t selected;
    uint8_t list_reading;
    bool radio_ok;

    furi_mutex_acquire(app->mutex, FuriWaitForever);
    count = app->sensor_count;
    selected = app->selected;
    list_reading = app->list_reading;
    radio_ok = app->radio_ok;

    canvas_clear(canvas);
    canvas_set_color(canvas, ColorBlack);
    const char* title = "Netatmo";
    char only[NETATMO_NAME_SIZE];
    if(app->only) {
        format_target(app, app->only, only, sizeof(only));
        title = only;
    }
    char status[24];
    if(!radio_ok) {
        snprintf(status, sizeof(status), "radio error");
    } else {
        /* The base station is not a module.  It sends every 6.4 s, so it is
         * only named while its signal is really there. */
        uint8_t modules = 0;
        uint8_t bases = 0;
        for(uint8_t i = 0; i < count; ++i) {
            const Sensor* sensor = &app->sensors[i];
            if(sensor->data.kind != NetatmoKindBase) {
                modules++;
            } else if(furi_get_tick() - sensor->last_seen < BASE_LOST_MS) {
                bases++;
            }
        }
        if(bases > 1) {
            snprintf(status, sizeof(status), "%u bases + %u", bases, modules);
        } else if(bases == 1) {
            snprintf(status, sizeof(status), "base + %u", modules);
        } else {
            snprintf(status, sizeof(status), "%u module%s", modules, modules == 1 ? "" : "s");
        }
    }
    if(radio_ok && count && list_reading == ListReadingCo2) title = "CO2 overview";
    if(radio_ok && count && list_reading == ListReadingModule) title = "Module status";
    bool finding = radio_ok && count && list_reading == ListReadingSignal;
    if(finding) {
        title = "Locate module";
        snprintf(status, sizeof(status), "dBm");
    }
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 2, 7, title);
    /* As small as the bar at the bottom */
    draw_tiny(canvas, 127 - strlen(status) * 4, 7, status);
    canvas_draw_line(canvas, 0, 8, 127, 8);

    uint8_t first = 0; /* row */
    if(count == 0) {
        canvas_set_font(canvas, FontPrimary);
        if(radio_ok) {
            canvas_draw_str_aligned(canvas, 64, 24, AlignCenter, AlignBottom, "Listening...");
            canvas_set_font(canvas, FontSecondary);
            char rssi_line[32];
            snprintf(
                rssi_line,
                sizeof(rssi_line),
                "%sbit/s   %ld dBm",
                radio_rate_name(app),
                (long)app->last_rssi_dbm);
            canvas_draw_str_aligned(canvas, 64, 35, AlignCenter, AlignBottom, rssi_line);
            canvas_draw_str_aligned(
                canvas,
                64,
                46,
                AlignCenter,
                AlignBottom,
                app->region_us ? "US band: experimental" :
                app->only      ? "Other devices are hidden" :
                                 "Outdoor, indoor, wind");
        } else {
            canvas_draw_str_aligned(canvas, 64, 36, AlignCenter, AlignBottom, "Radio init failed");
        }
    } else {
        if(selected >= LIST_ROWS) first = selected - LIST_ROWS + 1;
        const Sensor* nearest = finding ? nearest_sensor(app, in_reach, 0) : NULL;
        canvas_set_font(canvas, FontKeyboard);
        for(uint8_t row = 0; row < LIST_ROWS; ++row) {
            uint8_t index = first + row;
            if(index >= count) break;
            if(!app->sensors[index].used) continue;
            draw_sensor_row(
                canvas,
                &app->sensors[index],
                device_name(app, app->sensors[index].data.id),
                19 + row * LIST_ROW_STEP,
                index == selected,
                list_reading,
                app->fahrenheit,
                list_reading == ListReadingCo2 && co2_is_high(app, &app->sensors[index]),
                &app->sensors[index] == nearest,
                first > 0);
        }
        if(first > 0) draw_scrollbar(canvas, first, count);
    }

    canvas_set_color(canvas, ColorBlack);
    draw_status_bar(canvas, app, first == 0 && count > LIST_ROWS);

    furi_mutex_release(app->mutex);
}

static int32_t sin_deg_q8(int32_t deg) {
    static const uint8_t qsin[91] = {
        0,   4,   9,   13,  18,  22,  27,  31,  35,  40,  44,  49,  53,  57,  62,  66,
        70,  75,  79,  83,  87,  91,  96,  100, 104, 108, 112, 116, 120, 124, 127, 131,
        135, 139, 143, 146, 150, 153, 157, 160, 164, 167, 171, 174, 177, 180, 183, 186,
        190, 192, 195, 198, 201, 204, 206, 209, 211, 214, 216, 219, 221, 223, 225, 227,
        229, 231, 233, 235, 236, 238, 240, 241, 243, 244, 245, 246, 247, 248, 249, 250,
        251, 252, 253, 253, 254, 254, 254, 255, 255, 255, 255,
    };
    deg %= 360;
    if(deg < 0) deg += 360;
    if(deg <= 90) return qsin[deg];
    if(deg <= 180) return qsin[180 - deg];
    if(deg <= 270) return -(int32_t)qsin[deg - 180];
    return -(int32_t)qsin[360 - deg];
}

static int32_t cos_deg_q8(int32_t deg) {
    return sin_deg_q8(deg + 90);
}

static int32_t round_q8(int32_t val) {
    return (val + (val >= 0 ? 127 : -127)) / 255;
}

/* Tom Thumb 4x6 (CC0 / U8g2) for compact labels. */
const uint8_t u8g2_font_tom_thumb_4x6_tr[711] =
    "_\0\2\2\2\3\3\4\4\3\6\0\377\5\377\5\0\0\343\1\315\2\252 \5\340\315\0!\6\265\310"
    "\254\0\42\6\213\313$\25#\10\227\310\244\241\206\12$\10\227\310\215\70b\2%\10\227\310d\324F\1"
    "&\10\227\310(\65R\22'\5\251\313\10(\6\266\310\251\62)\10\226\310\304\224\24\0*\6\217\312\244"
    "\16+\7\217\311\245\225\0,\6\212\310)\0-\5\207\312\14.\5\245\310\4/\7\227\310Ve\4\60"
    "\7\227\310-k\1\61\6\226\310\255\6\62\7\227\310\350T\16\63\10\227\310\350\224\27\0\64\10\227\310$"
    "\65b\1\65\10\227\310\214\250\27\0\66\10\227\310\315\221F\0\67\10\227\310\314TF\0\70\10\227\310\214"
    "\64\324\10\71\10\227\310\214\64\342\2:\6\255\311\244\0;\6\222\310e\5<\7\227\310\246\272\0=\6"
    "\217\311\354\1>\7\227\310\344\252\4\77\10\227\310\314\224a\2@\7\227\310UC\13A\10\227\310UC"
    "\251\0B\10\227\310\250\264\322\2C\6\227\310\315ZD\10\227\310\250d-\0E\10\227\310\214\70\342\0"
    "F\10\227\310\214\70b\4G\10\227\310\315\221\222\0H\10\227\310$\65\224\12I\7\227\310\254X\15J"
    "\7\227\310\226\252\2K\10\227\310$\265\222\12L\7\227\310\304\346\0M\10\227\310\244\61\224\12N\10\227"
    "\310\244q\250\0O\7\227\310UV\5P\10\227\310\250\264b\4Q\10\227\310Uj$\1R\10\227\310"
    "\250\64V\1S\7\227\310\355\274\0T\7\227\310\254\330\2U\7\227\310$W\22V\10\227\310$\253L"
    "\0W\10\227\310$\65\206\12X\10\227\310$\325R\1Y\10\227\310$UV\0Z\7\227\310\314T\16"
    "[\7\227\310\214X\16\134\6\217\311\344\2]\7\227\310\314r\4^\5\213\313\65_\5\207\310\14`\6"
    "\212\313\304\0a\7\223\310\310\65\2b\10\227\310D\225\324\2c\6\223\310\315,d\10\227\310\246\245\222"
    "\0e\6\223\310\235\2f\10\227\310\246\264b\2g\10\227\307\35\61%\0h\10\227\310D\225\254\0i"
    "\6\265\310\244\1j\10\233\307f\30U\5k\10\227\310\304\264T\1l\7\227\310\310\326\0m\7\223\310"
    "<R\0n\7\223\310\250d\5o\7\223\310U\252\2p\10\227\307\250\244V\4q\10\227\307-\225d"
    "\0r\6\223\310\315\22s\10\223\310\215\70\22\0t\10\227\310\245\25\243\0u\7\223\310$+\11v\10"
    "\223\310$\65R\2w\7\223\310\244q\4x\7\223\310\244\62\25y\11\227\307$\225dJ\0z\7\223"
    "\310\254\221\6{\7\227\310\251:\12|\6\265\310(\1}\10\227\310\310\234\222\2~\6\213\313\215\4\0"
    "\0\0\4\377\377\0";

void draw_wind_rose(Canvas* canvas, int32_t cx, int32_t cy, int32_t r, int32_t deg) {
    canvas_draw_circle(canvas, cx, cy, r);

    int32_t s = sin_deg_q8(deg);
    int32_t c = cos_deg_q8(deg);

    int32_t tip_r = r - 3;
    int32_t tail_r = r - 4;
    int32_t tx = cx + round_q8(s * tip_r);
    int32_t ty = cy - round_q8(c * tip_r);
    int32_t bx = cx - round_q8(s * tail_r);
    int32_t by = cy + round_q8(c * tail_r);

    canvas_draw_line(canvas, bx, by, tx, ty);

    for(int32_t side = -1; side <= 1; side += 2) {
        int32_t bdeg = deg + 180 + side * 35;
        int32_t hx = tx + round_q8(sin_deg_q8(bdeg) * 4);
        int32_t hy = ty - round_q8(cos_deg_q8(bdeg) * 4);
        canvas_draw_line(canvas, tx, ty, hx, hy);
    }
}

static void draw_raw(Canvas* canvas, const NetatmoReading* data) {
    /* 10 bytes per line, first 30 bytes: enough to compare frames by eye. */
    for(uint8_t row = 0; row < 3; ++row) {
        char line[24] = "";
        for(uint8_t col = 0; col < 10; ++col) {
            uint8_t index = row * 10 + col;
            if(index >= data->raw_size) break;
            snprintf(line + col * 2, sizeof(line) - col * 2, "%02X", data->raw[index]);
        }
        canvas_draw_str(canvas, 2, 22 + row * 10, line);
    }
}

static void draw_tiny(Canvas* canvas, uint8_t x, uint8_t y, const char* text) {
    canvas_set_custom_u8g2_font(canvas, u8g2_font_tom_thumb_4x6_tr);
    canvas_draw_str(canvas, x, y, text);
    canvas_set_font(canvas, FontKeyboard);
}

#define HEARD_UNKNOWN 255

/* The detail page has one height of text: bold for the main values, plain for all others.
 * Both return where the text ends. */
static uint8_t draw_bold(Canvas* canvas, uint8_t x, uint8_t y, const char* text) {
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, x, y, text);
    x += canvas_string_width(canvas, text);
    canvas_set_font(canvas, FontSecondary);
    return x;
}

static uint8_t draw_plain(Canvas* canvas, uint8_t x, uint8_t y, const char* text) {
    canvas_draw_str(canvas, x, y, text);
    return x + canvas_string_width(canvas, text);
}

/* At the right edge; returns where it starts */
static uint8_t draw_right(Canvas* canvas, uint8_t y, const char* text) {
    uint8_t x = 127 - canvas_string_width(canvas, text);
    canvas_draw_str(canvas, x, y, text);
    return x;
}

/* Lines of the detail page */
#define LINE_STATUS 24
#define LINE_VALUE  37
#define LINE_MORE   49
#define LINE_BOTTOM 62

static void draw_climate(Canvas* canvas, const NetatmoReading* data, bool fahrenheit) {
    char text[10] = "--";
    if(data->fields & NetatmoFieldTemp) format_temp(data, fahrenheit, text, sizeof(text));
    draw_bold(canvas, 2, LINE_VALUE, text);
    snprintf(text, sizeof(text), "--");
    if(data->fields & NetatmoFieldHumidity) snprintf(text, sizeof(text), "%u%%", data->humidity);
    canvas_draw_xbm(canvas, 48, LINE_VALUE - 7, 5, 7, small_drop);
    draw_bold(canvas, 56, LINE_VALUE, text);
}

static void draw_co2(Canvas* canvas, const Sensor* sensor, bool high) {
    char text[12];
    bool raw = !sensor->co2_ppm;
    if(raw && !(sensor->data.fields & NetatmoFieldCo2)) {
        draw_plain(canvas, 2, LINE_MORE, "CO2 --");
        return;
    }
    uint8_t x = draw_plain(canvas, 2, LINE_MORE, raw ? "CO2 raw" : "CO2") + 4;
    snprintf(
        text, sizeof(text), "%lu", (unsigned long)(raw ? sensor->data.co2_raw : sensor->co2_ppm));
    x = draw_bold(canvas, x, LINE_MORE, text);
    if(!raw) x = draw_plain(canvas, x + 3, LINE_MORE, "ppm");
    if(high) { /* white on black */
        canvas_set_color(canvas, ColorXOR);
        canvas_draw_box(canvas, 0, LINE_MORE - 9, x + 2, 12);
        canvas_set_color(canvas, ColorBlack);
    }
    format_age(furi_get_tick() - sensor->last_co2, text, sizeof(text));
    x = draw_right(canvas, LINE_MORE, text);
    if(!co2_is_recent(sensor)) canvas_draw_xbm(canvas, x - 8, LINE_MORE - 6, 6, 6, small_clock);
}

static void draw_wind(Canvas* canvas, const Sensor* sensor) {
    const NetatmoReading* data = &sensor->data;
    char text[24];
    if(!(data->fields & NetatmoFieldWind)) {
        draw_plain(canvas, 2, LINE_VALUE, "--");
        return;
    }
    snprintf(text, sizeof(text), "%.1f", (double)data->wind_kmh);
    draw_plain(canvas, draw_bold(canvas, 2, LINE_VALUE, text) + 3, LINE_VALUE, "km/h");
    /* The arrow points where the wind blows to, while the text says where it comes from. */
    draw_wind_rose(canvas, 78, 35, 8, (int32_t)data->wind_dir_deg + 180);
    snprintf(text, sizeof(text), "max %.1f", (double)sensor->wind_max_kmh);
    draw_plain(canvas, 2, LINE_MORE, text);
    snprintf(
        text, sizeof(text), "%s %u", wind_dir_cardinal(data->wind_dir_deg), data->wind_dir_deg);
    draw_right(canvas, LINE_MORE, text);
}

/* Room and target temperature, and below them the valve: its own temperature, the demand for
 * heat, and how far it is open */
static void draw_valve(Canvas* canvas, const NetatmoReading* data, bool fahrenheit) {
    const NetatmoValve* valve = &data->valve;
    const char unit = fahrenheit ? 'F' : 'C';
    char text[20], temp[10];
    format_temp(data, fahrenheit, temp, sizeof(temp));
    uint8_t x = draw_bold(canvas, 2, LINE_VALUE, temp);
    format_tenths(valve->target, fahrenheit, temp, sizeof(temp));
    snprintf(text, sizeof(text), "to %s%c", temp, unit);
    draw_plain(canvas, x + 5, LINE_VALUE, text);
    format_tenths(valve->at_valve, fahrenheit, temp, sizeof(temp));
    snprintf(text, sizeof(text), "%s%c", temp, unit);
    canvas_draw_xbm(canvas, 2, LINE_MORE - 8, 9, 9, radiator_icon);
    draw_plain(canvas, 14, LINE_MORE, text);
    canvas_draw_xbm(canvas, 48, LINE_MORE - 8, 7, 9, fire_icon);
    snprintf(text, sizeof(text), "%u%%", valve->demand);
    draw_plain(canvas, 58, LINE_MORE, text);
    snprintf(text, sizeof(text), "open --");
    if(valve->open != NETATMO_OPEN_UNKNOWN) {
        snprintf(text, sizeof(text), "open %u%%", valve->open);
    }
    draw_right(canvas, LINE_MORE, text);
}

/* Base to module: how well the module hears its base */
static void draw_link_db(Canvas* canvas, uint8_t y, int8_t link_db) {
    char text[12] = "none";
    if(link_db > NETATMO_NO_SIGNAL) snprintf(text, sizeof(text), "%d dB", link_db);
    draw_direction(canvas, 2, y, false);
    draw_plain(canvas, 10, y, text);
}

/* Like the top line of a phone: how well module and base hear each other, and the battery */
static void draw_status(Canvas* canvas, const Sensor* sensor) {
    const NetatmoReading* data = &sensor->data;
    char text[12] = "--";
    if(data->fields & NetatmoFieldLink) draw_link_db(canvas, LINE_STATUS, data->link_db);
    /* Module to base: the share of answers it heard */
    draw_direction(canvas, 48, LINE_STATUS, true);
    if(base_hears_known(sensor)) {
        snprintf(text, sizeof(text), "%u%%", 100 - missed_percent(sensor));
    }
    draw_plain(canvas, 56, LINE_STATUS, text);
    if(!(data->fields & NetatmoFieldBattery)) return;
    bool known = netatmo_battery_percent_known(data);
    if(known) {
        snprintf(text, sizeof(text), "%u%%", netatmo_battery_percent(data));
        canvas_draw_str_aligned(canvas, 111, LINE_STATUS, AlignRight, AlignBottom, text);
        draw_battery(canvas, 113, LINE_STATUS - 7, netatmo_battery_level(data));
    }
    snprintf(
        text, sizeof(text), "%u.%02uV", data->battery_mv / 1000, data->battery_mv % 1000 / 10);
    draw_right(canvas, known ? LINE_VALUE : LINE_STATUS, text);
}

/* An XBM twice as large */
static void draw_double(
    Canvas* canvas,
    uint8_t x,
    uint8_t y,
    uint8_t width,
    uint8_t height,
    const uint8_t* icon) {
    const uint8_t row_size = (width + 7) / 8;
    for(uint8_t row = 0; row < height; ++row) {
        for(uint8_t col = 0; col < width; ++col) {
            if(!(icon[row * row_size + col / 8] & (1u << col % 8))) continue;
            canvas_draw_box(canvas, x + col * 2, y + row * 2, 2, 2);
        }
    }
}

/* The type of a module: 9x9, or twice as large */
void draw_kind(Canvas* canvas, uint8_t x, uint8_t y, NetatmoKind kind, bool large) {
    const uint8_t* icon = unknown_icon; /* not received yet, or undocumented */
    if(kind == NetatmoKindOutdoor) icon = sun_icon;
    if(kind == NetatmoKindIndoor) icon = house_icon;
    if(kind == NetatmoKindWind) icon = wind_icon;
    if(kind == NetatmoKindRain) icon = rain_icon;
    if(kind == NetatmoKindValve) icon = radiator_icon;
    if(kind == NetatmoKindThermostat) icon = thermometer_icon;
    if(large) {
        draw_double(canvas, x, y, 9, 9, icon);
    } else {
        canvas_draw_xbm(canvas, x, y, 9, 9, icon);
    }
}

/* 11x14, for heating */
void draw_flame(Canvas* canvas, uint8_t x, uint8_t y) {
    static const uint8_t flame[] = {0x10, 0x00, 0x30, 0x00, 0x70, 0x00, 0x78, 0x00, 0x7c, 0x01,
                                    0x7e, 0x03, 0xfe, 0x03, 0xff, 0x07, 0xdf, 0x07, 0x8f, 0x07,
                                    0x07, 0x07, 0x07, 0x07, 0x8e, 0x03, 0xf8, 0x00};
    canvas_draw_xbm(canvas, x, y, 11, 14, flame);
}

/* The kind of system: 13x9, or large 26x14 */
void draw_system(Canvas* canvas, uint8_t x, uint8_t y, NetatmoSystem system, bool large) {
    if(system == NetatmoSystemHeating && large) {
        draw_flame(canvas, x, y);
    } else if(system == NetatmoSystemHeating) {
        canvas_draw_xbm(canvas, x, y, 7, 9, fire_icon);
    } else if(system == NetatmoSystemWeather && large) {
        draw_double(canvas, x, y, 13, 7, weather_icon);
    } else if(system == NetatmoSystemWeather) {
        canvas_draw_xbm(canvas, x, y + 1, 13, 7, weather_icon);
    }
}

/* The modules of a base station.  The caller holds the mutex. */
void find_modules(const App* app, const NetatmoReading* base, BaseModules* modules) {
    for(uint8_t link = 0; link < base->link_count; ++link) {
        const Sensor* module = linked_sensor(app, base, link);
        modules->kinds[link] = module ? module->data.kind : NetatmoKindModule;
        modules->heard[link] = HEARD_UNKNOWN;
        if(module && base_hears_known(module)) {
            modules->heard[link] = 100 - missed_percent(module);
        }
    }
}

/* Their types, and how many of their answers the base heard, in the space from y = 14 to 53;
 * large if there is room */
void draw_modules(
    Canvas* canvas,
    const NetatmoReading* base,
    const BaseModules* modules,
    bool large) {
    const uint8_t count = base->link_count;
    const bool shares = count <= 10; /* else there is only room for a mark */
    const uint8_t columns = shares ? 5 : 8;
    const uint8_t width = !shares ? 16 : count <= 4 ? 32 : 25;
    const uint8_t left = (128 - MIN(count, columns) * width) / 2;
    large = large && count <= columns;
    const uint8_t size = large ? 18 : 9;
    const uint8_t top = large ? 17 : count <= columns ? 24 : 15;
    canvas_set_font(canvas, large && count <= 4 ? FontPrimary : FontSecondary);
    for(uint8_t i = 0; i < count; ++i) {
        const uint8_t value = base->links[i].value;
        const uint8_t heard = modules->heard[i];
        const uint8_t x = left + i % columns * width;
        const uint8_t y = top + i / columns * (shares ? 20 : 13);
        if(!shares) {
            draw_kind(canvas, x, y, modules->kinds[i], false);
            bool missed = value == NETATMO_POLL_MISSED || (heard != HEARD_UNKNOWN && heard < 100);
            if(missed) canvas_draw_str(canvas, x + 11, y + 8, "!");
            continue;
        }
        draw_kind(canvas, x + (width - size) / 2, y, modules->kinds[i], large);
        char text[8];
        if(heard != HEARD_UNKNOWN) {
            snprintf(text, sizeof(text), "%u%%", heard);
        } else if(value == NETATMO_POLL_HEARD || value == NETATMO_POLL_MISSED) {
            /* The Flipper does not receive the module: only the last poll */
            snprintf(text, sizeof(text), value == NETATMO_POLL_HEARD ? "yes" : "no");
        } else {
            snprintf(text, sizeof(text), "%02X", value); /* unknown meaning */
        }
        canvas_draw_str_aligned(
            canvas, x + width / 2, y + size + (large ? 11 : 9), AlignCenter, AlignBottom, text);
    }
}

/* The Flipper's signal, the dish, and the number of frames; at the left the offset of a
 * clock or else the sync word, then the firmware, or the system of a base */
static void draw_bottom(Canvas* canvas, const Sensor* sensor) {
    const NetatmoReading* data = &sensor->data;
    char text[24];
    snprintf(text, sizeof(text), "#%lu", (unsigned long)sensor->frames);
    uint8_t right = draw_right(canvas, LINE_BOTTOM, text) - 12;
    canvas_draw_xbm(canvas, right, LINE_BOTTOM - 8, 8, 8, dish);
    snprintf(text, sizeof(text), "%d dBm", sensor->rssi);
    right -= canvas_string_width(canvas, text) + 3;
    canvas_draw_str(canvas, right, LINE_BOTTOM, text);

    char part[12]; /* the more important one, if there is no room for both */
    if(data->clock) {
        netatmo_offset_format(sensor->clock_offset, part, sizeof(part));
        snprintf(text, sizeof(text), "offset %s", part);
    } else {
        snprintf(part, sizeof(part), "%04X", data->sync);
        snprintf(text, sizeof(text), "%s", part);
        if(data->fields & NetatmoFieldFirmware) {
            snprintf(text, sizeof(text), "%s fw%u", part, data->firmware);
        }
    }
    const uint8_t icon_width = sensor->system ? 16 : 0;
    bool fits = 2 + canvas_string_width(canvas, text) + icon_width + 3 <= right;
    uint8_t x = draw_plain(canvas, 2, LINE_BOTTOM, fits ? text : part) + 3;
    draw_system(canvas, x, LINE_BOTTOM - 8, sensor->system, false);
}

void draw_detail(Canvas* canvas, void* context) {
    App* app = app_from_model(context);
    Sensor sensor = {0};
    bool valid = false;

    furi_mutex_acquire(app->mutex, FuriWaitForever);
    if(app->sensor_count > 0 && app->selected < app->sensor_count) {
        sensor = app->sensors[app->selected];
        valid = sensor.used;
    }
    BaseModules modules;
    if(sensor.data.kind == NetatmoKindBase) find_modules(app, &sensor.data, &modules);
    char device[NETATMO_NAME_SIZE];
    format_device(app, sensor.data.id, device, sizeof(device));
    furi_mutex_release(app->mutex);

    canvas_clear(canvas);
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontPrimary);

    if(!valid) {
        canvas_draw_str_aligned(canvas, 64, 32, AlignCenter, AlignBottom, "No sensor selected");
        return;
    }

    const NetatmoReading* data = &sensor.data;
    char line[40];

    format_age(sensor_age(&sensor), line, sizeof(line));
    canvas_set_font(canvas, FontSecondary);
    uint16_t age_width = canvas_string_width(canvas, "88s");
    if(sensor_age(&sensor) > RECENT_MS) {
        /* Between the kind and the age */
        uint8_t clock_x = 126 - canvas_string_width(canvas, line) - 8;
        canvas_draw_xbm(canvas, clock_x, 3, 6, 6, small_clock);
        age_width = 126 - clock_x;
    }
    canvas_draw_str_aligned(
        canvas, 126 - age_width - 4, 10, AlignRight, AlignBottom, netatmo_kind_name(data->kind));
    canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, line);
    uint8_t right = age_width + 4 + canvas_string_width(canvas, netatmo_kind_name(data->kind));
    canvas_set_font(canvas, FontPrimary);
    draw_fitted(canvas, 2, 10, 120 - right, device);
    canvas_draw_line(canvas, 0, 13, 127, 13);

    canvas_set_font(canvas, FontSecondary);

    switch(data->kind) {
    case NetatmoKindIndoor:
    case NetatmoKindOutdoor:
        draw_climate(canvas, data, app->fahrenheit);
        if(data->kind == NetatmoKindIndoor) draw_co2(canvas, &sensor, co2_is_high(app, &sensor));
        break;
    case NetatmoKindWind:
        draw_wind(canvas, &sensor);
        break;
    case NetatmoKindRain:
        snprintf(line, sizeof(line), "Count %u (tips?)", data->rain_count);
        draw_plain(canvas, 2, LINE_VALUE, line);
        draw_plain(canvas, 2, LINE_MORE, "Rain ? mm");
        break;
    case NetatmoKindValve:
        draw_valve(canvas, data, app->fahrenheit);
        break;
    case NetatmoKindThermostat: {
        uint8_t x = draw_plain(canvas, 2, LINE_VALUE, "Target") + 4;
        format_tenths(data->valve.target, app->fahrenheit, line, sizeof(line));
        x = draw_bold(canvas, x, LINE_VALUE, line);
        draw_bold(canvas, x + 1, LINE_VALUE, app->fahrenheit ? "F" : "C");
        draw_plain(canvas, 2, LINE_MORE, "Room not known yet");
        break;
    }
    case NetatmoKindBase:
        draw_modules(canvas, data, &modules, false);
        break;
    case NetatmoKindOther:
        /* The bytes fill the lines above; equal widths make them easy to compare. */
        canvas_set_font(canvas, FontKeyboard);
        draw_raw(canvas, data);
        canvas_set_font(canvas, FontSecondary);
        if(data->fields & NetatmoFieldLink) draw_link_db(canvas, 52, data->link_db);
        break;
    default:
        draw_plain(canvas, 2, LINE_VALUE, "Waiting for a full");
        draw_plain(canvas, 2, LINE_MORE, "reading (~1 min)");
        break;
    }

    if(data->kind != NetatmoKindOther && data->kind != NetatmoKindBase) {
        draw_status(canvas, &sensor);
    }
    draw_bottom(canvas, &sensor);
}

bool main_input_callback(InputEvent* event, void* context) {
    App* app = context;

    if(event->key == InputKeyBack) {
        if(event->type == InputTypeShort || event->type == InputTypeLong) {
            /* Not at once: that ends the recording. */
            view_dispatcher_switch_to_view(app->dispatcher, ViewIdQuit);
            return true;
        }
        return false;
    }

    if(event->type == InputTypeShort || event->type == InputTypeRepeat) {
        switch(event->key) {
        case InputKeyUp:
            select_previous(app);
            refresh_view(app->view_main);
            return true;
        case InputKeyDown:
            select_next(app);
            refresh_view(app->view_main);
            return true;
        case InputKeyLeft:
            if(previous_list_reading(app)) {
                refresh_view(app->view_main);
            } else if(event->type == InputTypeShort) {
                /* Only a new press: the same key also changes values in there. */
                config_open(app, 0);
            }
            return true;
        case InputKeyRight:
            cycle_list_reading(app);
            refresh_view(app->view_main);
            return true;
        case InputKeyOk: {
            /* Still held after clearing the list: do not open a new sensor. */
            if(event->type != InputTypeShort) return true;
            furi_mutex_acquire(app->mutex, FuriWaitForever);
            bool has_sensors = app->sensor_count > 0;
            furi_mutex_release(app->mutex);
            if(has_sensors) {
                refresh_view(app->view_detail);
                view_dispatcher_switch_to_view(app->dispatcher, ViewIdDetail);
            }
            return true;
        }
        default:
            break;
        }
    } else if(event->type == InputTypeLong && event->key == InputKeyOk) {
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        bool has_sensors = app->sensor_count > 0;
        furi_mutex_release(app->mutex);
        if(has_sensors) ask_open(app, AskClearList);
        return true;
    }

    return false;
}

bool detail_input_callback(InputEvent* event, void* context) {
    App* app = context;

    if(event->key == InputKeyBack) {
        if(event->type == InputTypeShort || event->type == InputTypeLong) {
            refresh_view(app->view_main);
            view_dispatcher_switch_to_view(app->dispatcher, ViewIdMain);
            return true;
        }
        return false;
    }

    if(event->type == InputTypeShort || event->type == InputTypeRepeat) {
        switch(event->key) {
        case InputKeyUp:
            select_previous(app);
            refresh_view(app->view_detail);
            return true;
        case InputKeyDown:
            select_next(app);
            refresh_view(app->view_detail);
            return true;
        case InputKeyRight:
            if(event->type == InputTypeShort) trend_open(app);
            return true;
        case InputKeyLeft: {
            if(event->type != InputTypeShort) return true;
            furi_mutex_acquire(app->mutex, FuriWaitForever);
            uint32_t id = 0;
            if(app->selected < app->sensor_count) {
                const NetatmoReading* data = &app->sensors[app->selected].data;
                /* A calibrated one is indoor, even before its first full reading. */
                if(data->kind == NetatmoKindIndoor || calibration_find(app, data->id)) {
                    id = data->id;
                }
            }
            furi_mutex_release(app->mutex);
            if(id) calibrate_open(app, id, true);
            return true;
        }
        default:
            break;
        }
    } else if(event->type == InputTypeLong && event->key == InputKeyOk) {
        device_open(app);
        return true;
    }

    return false;
}
