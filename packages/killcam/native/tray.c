#define _GNU_SOURCE
#include <dbus/dbus.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <stddef.h>

#define SNI_PATH "/StatusNotifierItem"
#define MENU_PATH "/MenuBar"
#define SNI_IFACE "org.kde.StatusNotifierItem"
#define MENU_IFACE "com.canonical.dbusmenu"
#define PROP_IFACE "org.freedesktop.DBus.Properties"
#define WATCHER_SERVICE "org.kde.StatusNotifierWatcher"
#define WATCHER_PATH "/StatusNotifierWatcher"
#define WATCHER_IFACE "org.kde.StatusNotifierWatcher"

static DBusConnection *g_conn = NULL;
static char g_bus_name[128];
static uint8_t *g_icon = NULL;
static uint8_t *g_icon_argb = NULL;
static uint32_t g_icon_w = 0, g_icon_h = 0;
static int g_pending_action = 0;
static int g_registered = 0;
static char g_tooltip[512] = "Killcam";
static char g_icon_name[96] = "io.github.metruzanca.Killcam-white";
static char g_activation_token[512];
static char g_idle_icon_name[96] = "io.github.metruzanca.Killcam-white";
static int g_saving = 0;
static uint64_t g_last_register_ms = 0;

static void register_with_watcher(void);

static int desktop_is_gnome(void) {
    static const char *keys[] = { "XDG_CURRENT_DESKTOP", "XDG_SESSION_DESKTOP", "DESKTOP_SESSION" };
    int saw = 0;
    for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
        const char *v = getenv(keys[k]);
        if (!v || !*v) continue;
        saw = 1;
        char buf[256];
        size_t n = strlen(v);
        if (n >= sizeof(buf)) n = sizeof(buf) - 1;
        for (size_t i = 0; i < n; i++) buf[i] = (char)((v[i] >= 'A' && v[i] <= 'Z') ? v[i] + 32 : v[i]);
        buf[n] = '\0';
        if (strstr(buf, "gnome") != NULL) return 1;
    }
    return saw ? 0 : 1;
}

static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static void send_reply(DBusMessage *reply) {
    if (!reply || !g_conn) return;
    dbus_connection_send(g_conn, reply, NULL);
    dbus_connection_flush(g_conn);
    dbus_message_unref(reply);
}

static void send_empty_reply(DBusMessage *msg) {
    send_reply(dbus_message_new_method_return(msg));
}

static void send_error(DBusMessage *msg, const char *name, const char *text) {
    send_reply(dbus_message_new_error(msg, name, text));
}

static const char *property_signature(const char *name) {
    if (strcmp(name, "Category") == 0 || strcmp(name, "Id") == 0 || strcmp(name, "Title") == 0 ||
        strcmp(name, "Status") == 0 || strcmp(name, "IconName") == 0 ||
        strcmp(name, "AttentionIconName") == 0 || strcmp(name, "OverlayIconName") == 0 ||
        strcmp(name, "IconThemePath") == 0)
        return "s";
    if (strcmp(name, "WindowId") == 0) return "i";
    if (strcmp(name, "ItemIsMenu") == 0) return "b";
    if (strcmp(name, "Menu") == 0) return "o";
    if (strcmp(name, "IconPixmap") == 0 || strcmp(name, "AttentionIconPixmap") == 0 ||
        strcmp(name, "OverlayIconPixmap") == 0)
        return "a(iiay)";
    if (strcmp(name, "ToolTip") == 0) return "(sa(iiay)ss)";
    return NULL;
}

static void append_pixmap_array(DBusMessageIter *it) {
    DBusMessageIter arr, st, bytes;
    dbus_message_iter_open_container(it, DBUS_TYPE_ARRAY, "(iiay)", &arr);
    if (g_icon_argb && g_icon_w > 0 && g_icon_h > 0) {
        dbus_message_iter_open_container(&arr, DBUS_TYPE_STRUCT, NULL, &st);
        int32_t w = (int32_t)g_icon_w, h = (int32_t)g_icon_h;
        dbus_message_iter_append_basic(&st, DBUS_TYPE_INT32, &w);
        dbus_message_iter_append_basic(&st, DBUS_TYPE_INT32, &h);
        dbus_message_iter_open_container(&st, DBUS_TYPE_ARRAY, "y", &bytes);
        size_t count = (size_t)g_icon_w * (size_t)g_icon_h;
        for (size_t i = 0; i < count; i++) {
            uint8_t b = g_icon_argb[i * 4u + 0u];
            uint8_t g = g_icon_argb[i * 4u + 1u];
            uint8_t r = g_icon_argb[i * 4u + 2u];
            uint8_t a = g_icon_argb[i * 4u + 3u];
            if (g_saving && a > 0u) { b = 0x24u; g = 0x1bu; r = 0xe0u; }
            uint8_t px[4] = { b, g, r, a };
            for (size_t j = 0; j < 4u; j++) dbus_message_iter_append_basic(&bytes, DBUS_TYPE_BYTE, &px[j]);
        }
        dbus_message_iter_close_container(&st, &bytes);
        dbus_message_iter_close_container(&arr, &st);
    }
    dbus_message_iter_close_container(it, &arr);
}

static void write_property_value(DBusMessageIter *it, const char *name) {
    if (strcmp(name, "Category") == 0) {
        const char *v = "ApplicationStatus";
        dbus_message_iter_append_basic(it, DBUS_TYPE_STRING, &v);
    } else if (strcmp(name, "Id") == 0) {
        const char *v = "killcam";
        dbus_message_iter_append_basic(it, DBUS_TYPE_STRING, &v);
    } else if (strcmp(name, "Title") == 0) {
        const char *v = "Killcam";
        dbus_message_iter_append_basic(it, DBUS_TYPE_STRING, &v);
    } else if (strcmp(name, "Status") == 0) {
        const char *v = "Active";
        dbus_message_iter_append_basic(it, DBUS_TYPE_STRING, &v);
    } else if (strcmp(name, "WindowId") == 0) {
        int32_t v = 0;
        dbus_message_iter_append_basic(it, DBUS_TYPE_INT32, &v);
    } else if (strcmp(name, "ItemIsMenu") == 0) {
        dbus_bool_t v = FALSE;
        dbus_message_iter_append_basic(it, DBUS_TYPE_BOOLEAN, &v);
    } else if (strcmp(name, "Menu") == 0) {
        const char *v = MENU_PATH;
        dbus_message_iter_append_basic(it, DBUS_TYPE_OBJECT_PATH, &v);
    } else if (strcmp(name, "IconName") == 0) {
        const char *v = g_icon_name;
        dbus_message_iter_append_basic(it, DBUS_TYPE_STRING, &v);
    } else if (strcmp(name, "AttentionIconName") == 0 || strcmp(name, "OverlayIconName") == 0 ||
               strcmp(name, "IconThemePath") == 0) {
        const char *v = "";
        dbus_message_iter_append_basic(it, DBUS_TYPE_STRING, &v);
    } else if (strcmp(name, "IconPixmap") == 0 || strcmp(name, "AttentionIconPixmap") == 0 ||
               strcmp(name, "OverlayIconPixmap") == 0) {
        append_pixmap_array(it);
    } else if (strcmp(name, "ToolTip") == 0) {
        DBusMessageIter st, arr, empty;
        dbus_message_iter_open_container(it, DBUS_TYPE_STRUCT, NULL, &st);
        const char *tip = g_tooltip;
        dbus_message_iter_append_basic(&st, DBUS_TYPE_STRING, &tip);
        dbus_message_iter_open_container(&st, DBUS_TYPE_ARRAY, "(iiay)", &arr);
        dbus_message_iter_close_container(&st, &arr);
        const char *empty_s = "";
        dbus_message_iter_append_basic(&st, DBUS_TYPE_STRING, &empty_s);
        dbus_message_iter_append_basic(&st, DBUS_TYPE_STRING, &empty_s);
        dbus_message_iter_close_container(it, &st);
        (void)empty;
    }
}

static void dict_add_property(DBusMessageIter *dict, const char *name) {
    const char *sig = property_signature(name);
    if (!sig) return;
    DBusMessageIter de, var;
    if (!dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, NULL, &de)) return;
    dbus_message_iter_append_basic(&de, DBUS_TYPE_STRING, &name);
    if (!dbus_message_iter_open_container(&de, DBUS_TYPE_VARIANT, sig, &var)) {
        dbus_message_iter_close_container(dict, &de);
        return;
    }
    write_property_value(&var, name);
    dbus_message_iter_close_container(&de, &var);
    dbus_message_iter_close_container(dict, &de);
}

static const char *sni_properties[] = {
    "Category", "Id", "Title", "Status", "WindowId", "IconName", "IconPixmap",
    "ToolTip", "Menu", "ItemIsMenu", "IconThemePath", NULL
};

static void handle_properties_get(DBusMessage *msg) {
    DBusMessageIter it;
    if (!dbus_message_iter_init(msg, &it) || dbus_message_iter_get_arg_type(&it) != DBUS_TYPE_STRING)
        return send_error(msg, DBUS_ERROR_INVALID_ARGS, "missing interface");
    const char *iface = NULL;
    dbus_message_iter_get_basic(&it, &iface);
    if (!dbus_message_iter_next(&it) || dbus_message_iter_get_arg_type(&it) != DBUS_TYPE_STRING)
        return send_error(msg, DBUS_ERROR_INVALID_ARGS, "missing property");
    const char *prop = NULL;
    dbus_message_iter_get_basic(&it, &prop);
    const char *sig = property_signature(prop);
    if (!sig) return send_error(msg, DBUS_ERROR_INVALID_ARGS, "unknown property");
    DBusMessage *reply = dbus_message_new_method_return(msg);
    DBusMessageIter out, var;
    dbus_message_iter_init_append(reply, &out);
    dbus_message_iter_open_container(&out, DBUS_TYPE_VARIANT, sig, &var);
    write_property_value(&var, prop);
    dbus_message_iter_close_container(&out, &var);
    (void)iface;
    send_reply(reply);
}

static void handle_properties_get_all(DBusMessage *msg) {
    DBusMessage *reply = dbus_message_new_method_return(msg);
    DBusMessageIter out, dict;
    dbus_message_iter_init_append(reply, &out);
    dbus_message_iter_open_container(&out, DBUS_TYPE_ARRAY, "{sv}", &dict);
    for (size_t i = 0; sni_properties[i]; i++) dict_add_property(&dict, sni_properties[i]);
    dbus_message_iter_close_container(&out, &dict);
    send_reply(reply);
}

static bool menu_item_props(DBusMessageIter *dict, int32_t id) {
    const char *type = id == 3 ? "separator" : "standard";
    dbus_bool_t yes = TRUE;
    dbus_bool_t no = FALSE;
    DBusMessageIter de, var;
    if (id != 0) {
        const char *st = "type";
        dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, NULL, &de);
        dbus_message_iter_append_basic(&de, DBUS_TYPE_STRING, &st);
        dbus_message_iter_open_container(&de, DBUS_TYPE_VARIANT, "s", &var);
        dbus_message_iter_append_basic(&var, DBUS_TYPE_STRING, &type);
        dbus_message_iter_close_container(&de, &var);
        dbus_message_iter_close_container(dict, &de);
    }
    if (id == 0) {
        const char *k = "children-display";
        const char *v = "submenu";
        dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, NULL, &de);
        dbus_message_iter_append_basic(&de, DBUS_TYPE_STRING, &k);
        dbus_message_iter_open_container(&de, DBUS_TYPE_VARIANT, "s", &var);
        dbus_message_iter_append_basic(&var, DBUS_TYPE_STRING, &v);
        dbus_message_iter_close_container(&de, &var);
        dbus_message_iter_close_container(dict, &de);
    } else if (id != 3) {
        const char *label = id == 1 ? "Open Killcam" : id == 2 ? "Save clip now" : id == 4 ? "Quit" : "";
        const char *k = "label";
        dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, NULL, &de);
        dbus_message_iter_append_basic(&de, DBUS_TYPE_STRING, &k);
        dbus_message_iter_open_container(&de, DBUS_TYPE_VARIANT, "s", &var);
        dbus_message_iter_append_basic(&var, DBUS_TYPE_STRING, &label);
        dbus_message_iter_close_container(&de, &var);
        dbus_message_iter_close_container(dict, &de);
        const char *ek = "enabled";
        dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, NULL, &de);
        dbus_message_iter_append_basic(&de, DBUS_TYPE_STRING, &ek);
        dbus_message_iter_open_container(&de, DBUS_TYPE_VARIANT, "b", &var);
        dbus_message_iter_append_basic(&var, DBUS_TYPE_BOOLEAN, &yes);
        dbus_message_iter_close_container(&de, &var);
        dbus_message_iter_close_container(dict, &de);
    }
    const char *vk = "visible";
    dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, NULL, &de);
    dbus_message_iter_append_basic(&de, DBUS_TYPE_STRING, &vk);
    dbus_message_iter_open_container(&de, DBUS_TYPE_VARIANT, "b", &var);
    dbus_message_iter_append_basic(&var, DBUS_TYPE_BOOLEAN, &yes);
    dbus_message_iter_close_container(&de, &var);
    dbus_message_iter_close_container(dict, &de);
    (void)no;
    return true;
}

static void append_menu_item(DBusMessageIter *arr, int32_t id) {
    DBusMessageIter var, st, dict, children;
    dbus_message_iter_open_container(arr, DBUS_TYPE_VARIANT, "(ia{sv}av)", &var);
    dbus_message_iter_open_container(&var, DBUS_TYPE_STRUCT, NULL, &st);
    dbus_message_iter_append_basic(&st, DBUS_TYPE_INT32, &id);
    dbus_message_iter_open_container(&st, DBUS_TYPE_ARRAY, "{sv}", &dict);
    menu_item_props(&dict, id);
    dbus_message_iter_close_container(&st, &dict);
    dbus_message_iter_open_container(&st, DBUS_TYPE_ARRAY, "v", &children);
    if (id == 0) {
        append_menu_item(&children, 1);
        append_menu_item(&children, 2);
        append_menu_item(&children, 3);
        append_menu_item(&children, 4);
    }
    dbus_message_iter_close_container(&st, &children);
    dbus_message_iter_close_container(&var, &st);
    dbus_message_iter_close_container(arr, &var);
}

static void handle_menu_get_layout(DBusMessage *msg) {
    DBusMessage *reply = dbus_message_new_method_return(msg);
    DBusMessageIter out, st, arr;
    dbus_message_iter_init_append(reply, &out);
    uint32_t revision = 1;
    dbus_message_iter_append_basic(&out, DBUS_TYPE_UINT32, &revision);
    dbus_message_iter_open_container(&out, DBUS_TYPE_STRUCT, NULL, &st);
    int32_t root = 0;
    dbus_message_iter_append_basic(&st, DBUS_TYPE_INT32, &root);
    dbus_message_iter_open_container(&st, DBUS_TYPE_ARRAY, "{sv}", &arr);
    menu_item_props(&arr, 0);
    dbus_message_iter_close_container(&st, &arr);
    dbus_message_iter_open_container(&st, DBUS_TYPE_ARRAY, "v", &arr);
    append_menu_item(&arr, 1);
    append_menu_item(&arr, 2);
    append_menu_item(&arr, 3);
    append_menu_item(&arr, 4);
    dbus_message_iter_close_container(&st, &arr);
    dbus_message_iter_close_container(&out, &st);
    send_reply(reply);
}

static void append_group_item(DBusMessageIter *arr, int32_t id) {
    DBusMessageIter st, dict;
    dbus_message_iter_open_container(arr, DBUS_TYPE_STRUCT, NULL, &st);
    dbus_message_iter_append_basic(&st, DBUS_TYPE_INT32, &id);
    dbus_message_iter_open_container(&st, DBUS_TYPE_ARRAY, "{sv}", &dict);
    menu_item_props(&dict, id);
    dbus_message_iter_close_container(&st, &dict);
    dbus_message_iter_close_container(arr, &st);
}

static void handle_menu_get_group_properties(DBusMessage *msg) {
    DBusMessage *reply = dbus_message_new_method_return(msg);
    DBusMessageIter out, arr;
    dbus_message_iter_init_append(reply, &out);
    dbus_message_iter_open_container(&out, DBUS_TYPE_ARRAY, "(ia{sv})", &arr);
    DBusMessageIter in;
    if (dbus_message_iter_init(msg, &in) && dbus_message_iter_get_arg_type(&in) == DBUS_TYPE_ARRAY) {
        DBusMessageIter ids;
        dbus_message_iter_recurse(&in, &ids);
        while (dbus_message_iter_get_arg_type(&ids) == DBUS_TYPE_INT32) {
            int32_t id = 0;
            dbus_message_iter_get_basic(&ids, &id);
            append_group_item(&arr, id);
            dbus_message_iter_next(&ids);
        }
    }
    dbus_message_iter_close_container(&out, &arr);
    send_reply(reply);
}

static void handle_menu_get_property(DBusMessage *msg) {
    DBusMessageIter in;
    int32_t id = -1;
    const char *name = NULL;
    if (!dbus_message_iter_init(msg, &in)) return send_error(msg, DBUS_ERROR_INVALID_ARGS, "missing args");
    if (dbus_message_iter_get_arg_type(&in) != DBUS_TYPE_INT32) return send_error(msg, DBUS_ERROR_INVALID_ARGS, "bad id");
    dbus_message_iter_get_basic(&in, &id);
    if (!dbus_message_iter_next(&in) || dbus_message_iter_get_arg_type(&in) != DBUS_TYPE_STRING)
        return send_error(msg, DBUS_ERROR_INVALID_ARGS, "bad property");
    dbus_message_iter_get_basic(&in, &name);
    const char *type = strcmp(name, "label") == 0 ? "s" : strcmp(name, "enabled") == 0 || strcmp(name, "visible") == 0 ? "b" : NULL;
    if (!type) return send_error(msg, DBUS_ERROR_INVALID_ARGS, "unknown property");
    DBusMessage *reply = dbus_message_new_method_return(msg);
    DBusMessageIter out, var;
    dbus_message_iter_init_append(reply, &out);
    dbus_message_iter_open_container(&out, DBUS_TYPE_VARIANT, type, &var);
    if (type[0] == 's') {
        const char *label = id == 1 ? "Open Killcam" : id == 2 ? "Save clip now" : id == 4 ? "Quit" : "";
        if (strcmp(name, "type") == 0) label = id == 3 ? "separator" : "standard";
        dbus_message_iter_append_basic(&var, DBUS_TYPE_STRING, &label);
    } else {
        dbus_bool_t v = TRUE;
        dbus_message_iter_append_basic(&var, DBUS_TYPE_BOOLEAN, &v);
    }
    dbus_message_iter_close_container(&out, &var);
    send_reply(reply);
}

static void handle_menu_event(DBusMessage *msg) {
    DBusMessageIter in;
    int32_t id = -1;
    const char *event = NULL;
    if (dbus_message_iter_init(msg, &in) && dbus_message_iter_get_arg_type(&in) == DBUS_TYPE_INT32) {
        dbus_message_iter_get_basic(&in, &id);
        if (dbus_message_iter_next(&in) && dbus_message_iter_get_arg_type(&in) == DBUS_TYPE_STRING) {
            dbus_message_iter_get_basic(&in, &event);
            if (event && strcmp(event, "clicked") == 0) {
                if (id == 1) g_pending_action = 1;
                else if (id == 2) g_pending_action = 2;
                else if (id == 4) g_pending_action = 4;
            }
        }
    }
    send_empty_reply(msg);
}

static void handle_menu_message(DBusMessage *msg, const char *iface, const char *member) {
    if (iface == NULL || strcmp(iface, MENU_IFACE) != 0) {
        return send_error(msg, DBUS_ERROR_UNKNOWN_INTERFACE, "unknown interface");
    }
    if (strcmp(member, "GetLayout") == 0) return handle_menu_get_layout(msg);
    if (strcmp(member, "GetGroupProperties") == 0) return handle_menu_get_group_properties(msg);
    if (strcmp(member, "GetProperty") == 0) return handle_menu_get_property(msg);
    if (strcmp(member, "Event") == 0) return handle_menu_event(msg);
    if (strcmp(member, "AboutToShow") == 0 || strcmp(member, "AboutToShowGroup") == 0) {
        if (strcmp(member, "AboutToShow") == 0) {
            DBusMessage *reply = dbus_message_new_method_return(msg);
            DBusMessageIter out;
            dbus_bool_t no = FALSE;
            dbus_message_iter_init_append(reply, &out);
            dbus_message_iter_append_basic(&out, DBUS_TYPE_BOOLEAN, &no);
            return send_reply(reply);
        }
        DBusMessage *reply = dbus_message_new_method_return(msg);
        DBusMessageIter out, arr;
        dbus_message_iter_init_append(reply, &out);
        dbus_message_iter_open_container(&out, DBUS_TYPE_ARRAY, "ia{sv}", &arr);
        dbus_message_iter_close_container(&out, &arr);
        return send_reply(reply);
    }
    send_error(msg, DBUS_ERROR_UNKNOWN_METHOD, "unknown menu method");
}

static void handle_sni_message(DBusMessage *msg, const char *iface, const char *member) {
    if (iface && strcmp(iface, PROP_IFACE) == 0) {
        if (strcmp(member, "Get") == 0) return handle_properties_get(msg);
        if (strcmp(member, "GetAll") == 0) return handle_properties_get_all(msg);
        if (strcmp(member, "Set") == 0)
            return send_error(msg, "org.freedesktop.DBus.Error.PropertyReadOnly", "read-only");
        return send_error(msg, DBUS_ERROR_UNKNOWN_METHOD, "unknown properties method");
    }
    if (!iface || strcmp(iface, SNI_IFACE) != 0) {
        return send_error(msg, DBUS_ERROR_UNKNOWN_INTERFACE, "unknown interface");
    }
    if (strcmp(member, "ProvideXdgActivationToken") == 0) {
        DBusMessageIter in;
        if (dbus_message_iter_init(msg, &in) && dbus_message_iter_get_arg_type(&in) == DBUS_TYPE_STRING) {
            const char *token = NULL;
            dbus_message_iter_get_basic(&in, &token);
            if (token) snprintf(g_activation_token, sizeof(g_activation_token), "%s", token);
        }
        return send_empty_reply(msg);
    }
    if (strcmp(member, "Activate") == 0) {
        g_pending_action = 1;
        return send_empty_reply(msg);
    }
    if (strcmp(member, "SecondaryActivate") == 0 || strcmp(member, "ContextMenu") == 0) {
        return send_empty_reply(msg);
    }
    send_error(msg, DBUS_ERROR_UNKNOWN_METHOD, "unknown item method");
}

static void dispatch_message(DBusMessage *msg) {
    if (dbus_message_get_type(msg) == DBUS_MESSAGE_TYPE_SIGNAL) {
        const char *iface = dbus_message_get_interface(msg);
        const char *member = dbus_message_get_member(msg);
        if (iface && strcmp(iface, "org.freedesktop.DBus") == 0 &&
            member && strcmp(member, "NameOwnerChanged") == 0) {
            DBusMessageIter it;
            if (dbus_message_iter_init(msg, &it) && dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_STRING) {
                const char *name = NULL;
                dbus_message_iter_get_basic(&it, &name);
                if (name && strcmp(name, WATCHER_SERVICE) == 0) {
                    g_registered = 0;
                    const char *new_owner = NULL;
                    if (dbus_message_iter_next(&it) && dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_STRING) {
                        if (dbus_message_iter_next(&it) && dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_STRING) {
                            dbus_message_iter_get_basic(&it, &new_owner);
                        }
                    }
                    if (new_owner && new_owner[0] != '\0') register_with_watcher();
                }
            }
        }
        return;
    }
    if (dbus_message_get_type(msg) != DBUS_MESSAGE_TYPE_METHOD_CALL) return;
    const char *path = dbus_message_get_path(msg);
    const char *iface = dbus_message_get_interface(msg);
    const char *member = dbus_message_get_member(msg);
    if (!path || !member) return;
    bool no_reply = (dbus_message_get_no_reply(msg) != 0);
    if (strcmp(path, SNI_PATH) == 0) {
        if (iface && strcmp(iface, PROP_IFACE) == 0) handle_sni_message(msg, iface, member);
        else if (iface && strcmp(iface, SNI_IFACE) == 0) handle_sni_message(msg, iface, member);
        else handle_sni_message(msg, iface, member);
    } else if (strcmp(path, MENU_PATH) == 0) {
        if (iface && strcmp(iface, PROP_IFACE) == 0) {
            if (strcmp(member, "GetAll") == 0) {
                DBusMessage *reply = dbus_message_new_method_return(msg);
                DBusMessageIter out, dict;
                dbus_message_iter_init_append(reply, &out);
                dbus_message_iter_open_container(&out, DBUS_TYPE_ARRAY, "{sv}", &dict);
                dbus_message_iter_close_container(&out, &dict);
                send_reply(reply);
            } else {
                send_error(msg, DBUS_ERROR_UNKNOWN_METHOD, "unknown properties method");
            }
        } else {
            handle_menu_message(msg, iface, member);
        }
    } else {
        send_error(msg, DBUS_ERROR_UNKNOWN_OBJECT, "unknown object");
    }
    (void)no_reply;
}

static void register_with_watcher(void) {
    if (!g_conn) return;
    g_last_register_ms = now_ms();
    DBusMessage *m = dbus_message_new_method_call(WATCHER_SERVICE, WATCHER_PATH, WATCHER_IFACE,
                                                  "RegisterStatusNotifierItem");
    if (!m) return;
    const char *svc = g_bus_name;
    DBusMessageIter it;
    dbus_message_iter_init_append(m, &it);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &svc);
    dbus_message_set_no_reply(m, TRUE);
    g_registered = dbus_connection_send(g_conn, m, NULL) ? 1 : 0;
    if (g_registered) dbus_connection_flush(g_conn);
    dbus_message_unref(m);
}

static void emit_icon_changed(void) {
    if (!g_conn) return;
    DBusMessage *changed = dbus_message_new_signal(SNI_PATH, PROP_IFACE, "PropertiesChanged");
    if (changed) {
        DBusMessageIter it, dict, de, var, invalid;
        dbus_message_iter_init_append(changed, &it);
        const char *iface = SNI_IFACE;
        dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &iface);
        dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &dict);
        const char *key = "IconName";
        dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, NULL, &de);
        dbus_message_iter_append_basic(&de, DBUS_TYPE_STRING, &key);
        dbus_message_iter_open_container(&de, DBUS_TYPE_VARIANT, "s", &var);
        const char *value = g_icon_name;
        dbus_message_iter_append_basic(&var, DBUS_TYPE_STRING, &value);
        dbus_message_iter_close_container(&de, &var);
        dbus_message_iter_close_container(&dict, &de);
        key = "IconPixmap";
        dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, NULL, &de);
        dbus_message_iter_append_basic(&de, DBUS_TYPE_STRING, &key);
        dbus_message_iter_open_container(&de, DBUS_TYPE_VARIANT, "a(iiay)", &var);
        append_pixmap_array(&var);
        dbus_message_iter_close_container(&de, &var);
        dbus_message_iter_close_container(&dict, &de);
        dbus_message_iter_close_container(&it, &dict);
        dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "s", &invalid);
        dbus_message_iter_close_container(&it, &invalid);
        dbus_connection_send(g_conn, changed, NULL);
        dbus_message_unref(changed);
    }
    DBusMessage *new_icon = dbus_message_new_signal(SNI_PATH, SNI_IFACE, "NewIcon");
    if (new_icon) {
        dbus_connection_send(g_conn, new_icon, NULL);
        dbus_message_unref(new_icon);
    }
    dbus_connection_flush(g_conn);
}

int32_t killcam_tray_start(const uint8_t *icon, size_t icon_len, uint64_t w, uint64_t h) {
    if (g_conn) return 1;
    g_icon_w = (uint32_t)w;
    g_icon_h = (uint32_t)h;
    size_t expect = (size_t)w * (size_t)h * 4u;
    if (icon && icon_len >= expect && expect > 0) {
        g_icon = malloc(icon_len);
        g_icon_argb = malloc(expect);
        if (!g_icon || !g_icon_argb) return 0;
        memcpy(g_icon, icon, icon_len);
        for (size_t i = 0; i < (size_t)w * (size_t)h; i++) {
            uint8_t r = icon[i * 4 + 0], g = icon[i * 4 + 1], b = icon[i * 4 + 2], a = icon[i * 4 + 3];
            g_icon_argb[i * 4 + 0] = b;
            g_icon_argb[i * 4 + 1] = g;
            g_icon_argb[i * 4 + 2] = r;
            g_icon_argb[i * 4 + 3] = a;
        }
    }
    dbus_threads_init_default();
    DBusError err;
    dbus_error_init(&err);
    g_conn = dbus_bus_get_private(DBUS_BUS_SESSION, &err);
    if (!g_conn) {
        dbus_error_free(&err);
        return 0;
    }
    dbus_connection_set_exit_on_disconnect(g_conn, FALSE);
    snprintf(g_idle_icon_name, sizeof(g_idle_icon_name), "%s",
             desktop_is_gnome() ? "io.github.metruzanca.Killcam-white" : "io.github.metruzanca.Killcam-symbolic");
    snprintf(g_icon_name, sizeof(g_icon_name), "%s", g_saving ? "io.github.metruzanca.Killcam-recording" : g_idle_icon_name);
    snprintf(g_bus_name, sizeof(g_bus_name), "org.kde.StatusNotifierItem-killcam-1");
    int ret = dbus_bus_request_name(g_conn, g_bus_name,
                                    DBUS_NAME_FLAG_DO_NOT_QUEUE | DBUS_NAME_FLAG_ALLOW_REPLACEMENT, &err);
    if (dbus_error_is_set(&err) || ret != DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER) {
        dbus_error_free(&err);
        dbus_connection_close(g_conn);
        dbus_connection_unref(g_conn);
        g_conn = NULL;
        return 0;
    }
    dbus_bus_add_match(g_conn,
                       "type='signal',sender='org.freedesktop.DBus',"
                       "interface='org.freedesktop.DBus',member='NameOwnerChanged',"
                       "arg0='org.kde.StatusNotifierWatcher'",
                       &err);
    if (dbus_error_is_set(&err)) dbus_error_free(&err);
    dbus_connection_flush(g_conn);
    register_with_watcher();
    return 1;
}

uint64_t killcam_tray_take_activation_token(uint8_t *out, uint64_t cap) {
    size_t len = strlen(g_activation_token);
    if (!out || cap == 0uLL) return (uint64_t)len;
    if (cap <= len) {
        g_activation_token[0] = '\0';
        return 0uLL;
    }
    memcpy(out, g_activation_token, len);
    out[len] = 0u;
    g_activation_token[0] = '\0';
    return (uint64_t)len;
}

int32_t killcam_tray_poll(void) {
    if (!g_conn) return 0;
    if (!g_registered && now_ms() - g_last_register_ms > 5000u) {
        register_with_watcher();
    }
    dbus_connection_read_write(g_conn, 0);
    DBusMessage *msg;
    while ((msg = dbus_connection_pop_message(g_conn)) != NULL) {
        dispatch_message(msg);
        dbus_message_unref(msg);
    }
    dbus_connection_flush(g_conn);
    int action = g_pending_action;
    g_pending_action = 0;
    return action;
}

void killcam_tray_set_tooltip(const uint8_t *text, size_t len) {
    size_t n = len < sizeof(g_tooltip) - 1 ? len : sizeof(g_tooltip) - 1;
    if (text && n > 0) memcpy(g_tooltip, text, n);
    g_tooltip[n] = '\0';
}

void killcam_tray_set_saving(int32_t saving) {
    int next = saving != 0 ? 1 : 0;
    if (g_saving == next) return;
    g_saving = next;
    snprintf(g_icon_name, sizeof(g_icon_name), "%s", g_saving ? "io.github.metruzanca.Killcam-recording" : g_idle_icon_name);
    emit_icon_changed();
}

void killcam_tray_stop(void) {
    if (!g_conn) return;
    DBusError err;
    dbus_error_init(&err);
    dbus_bus_release_name(g_conn, g_bus_name, &err);
    dbus_error_free(&err);
    dbus_connection_close(g_conn);
    dbus_connection_unref(g_conn);
    g_conn = NULL;
    g_registered = 0;
    g_activation_token[0] = '\0';
    free(g_icon);
    free(g_icon_argb);
    g_icon = NULL;
    g_icon_argb = NULL;
}
