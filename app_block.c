/* Naming a device, removing it from the list, blocking and unblocking it. */
#include "app.h"

#include <notification/notification_messages.h>

bool is_blocked(const App* app, uint32_t id) {
    return netatmo_is_blocked(app->blocked, BLOCK_MAX, id);
}

/* Replaces one entry and saves the list: (0, id) blocks a device, (id, 0) unblocks it. */
static bool blocklist_replace(App* app, uint32_t from, uint32_t to) {
    for(uint8_t i = 0; i < BLOCK_MAX; ++i) {
        if(app->blocked[i] != from) continue;
        app->blocked[i] = to;
        return blocklist_save(app);
    }
    return false; /* full */
}

/* --- Names --- */

/* NULL without one.  Other threads than that of the app must hold app->mutex. */
const char* device_name(const App* app, uint32_t id) {
    for(uint8_t i = 0; i < NAME_MAX_COUNT; ++i) {
        if(id && app->names[i].id == id) return app->names[i].name;
    }
    return NULL;
}

/* Name of a device, or its ID.  The same rule for the mutex. */
void format_device(const App* app, uint32_t id, char* out, size_t size) {
    const char* name = device_name(app, id);
    if(name) {
        snprintf(out, size, "%s", name);
    } else {
        snprintf(out, size, "%08lX", (unsigned long)id);
    }
}

/* For Config: the start of the name or the last six digits, as no more fits between the
 * arrows. */
void format_device_short(const App* app, uint32_t id, char* out, size_t size) {
    const char* name = device_name(app, id);
    if(name) {
        snprintf(out, size, "%.7s", name);
    } else {
        snprintf(out, size, "%06lX", (unsigned long)(id & 0xFFFFFF));
    }
}

/* An empty name deletes it.  False if there are too many names or saving failed. */
static bool name_store(App* app, uint32_t id, const char* name) {
    NetatmoName* entry = NULL;
    for(uint8_t i = 0; i < NAME_MAX_COUNT; ++i) {
        if(app->names[i].id == id) {
            entry = &app->names[i];
            break;
        }
        if(!entry && !app->names[i].id) entry = &app->names[i]; /* free */
    }
    if(!entry) return false;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    netatmo_name_copy(name, entry->name);
    entry->id = entry->name[0] ? id : 0;
    furi_mutex_release(app->mutex);
    return names_save(app);
}

static void name_entered(void* context) {
    App* app = context;
    bool ok = name_store(app, app->device_id, app->name_text);
    notification_message(app->notifications, ok ? &sequence_success : &sequence_error);
    refresh_view(app->view_detail);
    view_dispatcher_switch_to_view(app->dispatcher, ViewIdDetail);
}

static void name_open(App* app) {
    const char* name = device_name(app, app->device_id);
    snprintf(app->name_text, sizeof(app->name_text), "%s", name ? name : "");
    snprintf(
        app->ask_header, sizeof(app->ask_header), "Name of %08lX", (unsigned long)app->device_id);
    text_input_reset(app->name_input);
    text_input_set_header_text(app->name_input, app->ask_header);
    text_input_set_result_callback(
        app->name_input, name_entered, app, app->name_text, sizeof(app->name_text), false);
    view_dispatcher_switch_to_view(app->dispatcher, ViewIdName);
}

/* --- Questions --- */

static uint32_t back_to_main(void* context) {
    UNUSED(context);
    return ViewIdMain;
}

static uint32_t back_to_device(void* context) {
    UNUSED(context);
    return ViewIdDevice;
}

static uint32_t back_to_config(void* context) {
    UNUSED(context);
    return ViewIdConfig;
}

void ask_result(DialogExResult result, void* context) {
    App* app = context;
    if(result == DialogExResultCenter) return;
    bool yes = result == DialogExResultRight;
    uint32_t view = ViewIdMain;
    switch(app->ask) {
    case AskClearList:
        if(yes) clear_sensors(app);
        break;
    case AskBlock:
        if(yes) {
            bool ok = blocklist_replace(app, 0, app->device_id);
            if(is_blocked(app, app->device_id)) remove_device(app, app->device_id);
            notification_message(app->notifications, ok ? &sequence_success : &sequence_error);
        } else {
            view = ViewIdDevice;
        }
        break;
    case AskUnblock:
        if(yes) {
            bool ok = blocklist_replace(app, app->device_id, 0);
            notification_message(app->notifications, ok ? &sequence_success : &sequence_error);
            config_open(app, 0);
            return;
        }
        view = ViewIdConfig;
        break;
    }
    refresh_view(app->view_main);
    view_dispatcher_switch_to_view(app->dispatcher, view);
}

void ask_open(App* app, Ask ask) {
    static const struct {
        const char* header; /* followed by the device and a question mark */
        const char* text;
        const char* yes;
        ViewNavigationCallback back;
    } asks[] = {
        [AskClearList] =
            {NULL,
             "It fills again with the next\nsignals. Saved data stays.",
             "Clear",
             back_to_main},
        [AskBlock] =
            {"Block",
             "Never shown or saved again,\nuntil unblocked in Config.",
             "Block",
             back_to_device},
        [AskUnblock] = {"Unblock", "It returns with its next\nsignals.", "Unblock", back_to_config},
    };
    app->ask = ask;
    if(asks[ask].header) {
        char device[NETATMO_NAME_SIZE];
        format_device(app, app->device_id, device, sizeof(device));
        snprintf(app->ask_header, sizeof(app->ask_header), "%s %s?", asks[ask].header, device);
    } else {
        snprintf(app->ask_header, sizeof(app->ask_header), "Clear the list?");
    }
    DialogEx* dialog = app->ask_dialog;
    dialog_ex_set_header(dialog, app->ask_header, 64, 4, AlignCenter, AlignTop);
    dialog_ex_set_text(dialog, asks[ask].text, 64, 33, AlignCenter, AlignCenter);
    dialog_ex_set_left_button_text(dialog, "Cancel");
    dialog_ex_set_right_button_text(dialog, asks[ask].yes);
    view_set_previous_callback(dialog_ex_get_view(dialog), asks[ask].back);
    view_dispatcher_switch_to_view(app->dispatcher, ViewIdClear);
}

/* --- Name, remove or block the device of the detail page --- */

TextInput* name_input_alloc(void) {
    TextInput* input = text_input_alloc();
    view_set_previous_callback(text_input_get_view(input), back_to_device);
    return input;
}

typedef enum {
    DeviceKeep, /* first: holding OK a little too long is easy */
    DeviceSetName,
    DeviceDeleteName, /* only with a name */
    DeviceRemove,
    DeviceBlock,
    DeviceOptionCount,
} DeviceOption;

void device_open(App* app) {
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    app->device_id = app->selected < app->sensor_count ? app->sensors[app->selected].data.id : 0;
    furi_mutex_release(app->mutex);
    if(!app->device_id) return;
    app->device_option = DeviceKeep;
    view_dispatcher_switch_to_view(app->dispatcher, ViewIdDevice);
}

void draw_device(Canvas* canvas, void* context) {
    App* app = app_from_model(context);
    char device[NETATMO_NAME_SIZE];
    char id[10] = "";
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    bool named = device_name(app, app->device_id) != NULL;
    format_device(app, app->device_id, device, sizeof(device));
    furi_mutex_release(app->mutex);
    if(named) snprintf(id, sizeof(id), "%08lX", (unsigned long)app->device_id);

    canvas_clear(canvas);
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, id);
    uint8_t width = 120 - canvas_string_width(canvas, id);
    canvas_set_font(canvas, FontPrimary);
    draw_fitted(canvas, 2, 10, width, device);
    canvas_draw_line(canvas, 0, 12, 127, 12);
    canvas_set_font(canvas, FontSecondary);

    const char* options[DeviceOptionCount];
    uint8_t count = 0;
    options[count++] = "Keep it";
    options[count++] = named ? "Change name" : "Set name";
    if(named) options[count++] = "Delete name";
    options[count++] = "Remove until its next signal";
    options[count++] = "Block permanently";
    uint8_t selected = app->device_option;
    if(!named && selected > DeviceDeleteName) selected--;
    draw_options(canvas, options, count, selected);
}

bool device_input_callback(InputEvent* event, void* context) {
    App* app = context;
    bool back = event->key == InputKeyBack;
    if(event->type != InputTypeShort && !(back && event->type == InputTypeLong)) return false;

    bool named = device_name(app, app->device_id) != NULL;
    uint8_t option = app->device_option;
    int8_t step = event->key == InputKeyUp ? DeviceOptionCount - 1 : event->key == InputKeyDown;
    if(step) {
        do {
            option = (option + step) % DeviceOptionCount;
        } while(option == DeviceDeleteName && !named);
    }
    app->device_option = option;
    refresh_view(app->view_device);
    if(back || (event->key == InputKeyOk && option == DeviceKeep)) {
        refresh_view(app->view_detail);
        view_dispatcher_switch_to_view(app->dispatcher, ViewIdDetail);
        return true;
    }
    if(event->key != InputKeyOk) return true;
    if(option == DeviceSetName) {
        name_open(app);
    } else if(option == DeviceDeleteName) {
        bool ok = name_store(app, app->device_id, "");
        notification_message(app->notifications, ok ? &sequence_success : &sequence_error);
        app->device_option = DeviceSetName; /* there is nothing to delete now */
        refresh_view(app->view_device);
    } else if(option == DeviceRemove) {
        remove_device(app, app->device_id);
        refresh_view(app->view_main);
        view_dispatcher_switch_to_view(app->dispatcher, ViewIdMain);
    } else {
        ask_open(app, AskBlock);
    }
    return true;
}

/* --- Config: choose a blocked device, OK unblocks it --- */

static uint32_t config_blocked_id(const App* app, uint8_t index) {
    for(uint8_t i = 0; i < BLOCK_MAX; ++i) {
        if(app->blocked[i] && !index--) return app->blocked[i];
    }
    return 0;
}

void config_show_blocked(App* app, bool reset) {
    if(reset) {
        uint8_t count = 0;
        while(count < BLOCK_MAX && config_blocked_id(app, count))
            count++;
        variable_item_set_values_count(app->config_blocked, count ? count : 1);
        variable_item_set_current_value_index(app->config_blocked, 0);
    }
    uint32_t id =
        config_blocked_id(app, variable_item_get_current_value_index(app->config_blocked));
    char text[8] = "none";
    if(id) format_device_short(app, id, text, sizeof(text));
    variable_item_set_current_value_text(app->config_blocked, text);
}

void config_blocked_changed(VariableItem* item) {
    config_show_blocked(variable_item_get_context(item), false);
}

void config_ask_unblock(App* app) {
    uint32_t id =
        config_blocked_id(app, variable_item_get_current_value_index(app->config_blocked));
    if(!id) return;
    app->device_id = id;
    ask_open(app, AskUnblock);
}
