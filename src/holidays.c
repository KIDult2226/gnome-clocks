/*
 * Y900 fork: Chinese statutory holiday calendar used by alarm holiday skipping.
 *
 * Loads the embedded State Council 2025-2027 holiday/workday table from the
 * GResource, then replaces whole years from /etc/gnome-clocks/holidays.json and
 * ~/.config/gnome-clocks/holidays.json (same JSON schema).
 */

#include <glib.h>
#include <json-glib/json-glib.h>
#include <stdio.h>
#include <string.h>

static GHashTable *holiday_dates = NULL;
static GHashTable *workday_dates = NULL;
static gsize holidays_initialized = 0;

static void clear_year (GHashTable *dates, const char *year)
{
    GHashTableIter iter;
    gpointer key;
    gchar *prefix;
    GList *remove = NULL;

    prefix = g_strdup_printf ("%s-", year);
    g_hash_table_iter_init (&iter, dates);
    while (g_hash_table_iter_next (&iter, &key, NULL)) {
        if (g_str_has_prefix ((const char *) key, prefix))
            remove = g_list_prepend (remove, g_strdup ((const char *) key));
    }
    for (GList *l = remove; l != NULL; l = l->next)
        g_hash_table_remove (dates, l->data);
    g_list_free_full (remove, g_free);
    g_free (prefix);
}

static void add_date (const char *value, GHashTable *target, GHashTable *other)
{
    int year, month, day;
    GDate date;
    char key[16];

    if (value == NULL || sscanf (value, "%4d-%2d-%2d", &year, &month, &day) != 3)
        return;
    g_date_clear (&date, 1);
    g_date_set_dmy (&date, (GDateDay) day, (GDateMonth) month, (GDateYear) year);
    if (!g_date_valid (&date))
        return;
    g_snprintf (key, sizeof key, "%04d-%02d-%02d", year, month, day);
    g_hash_table_add (target, g_strdup (key));
    if (other != NULL)
        g_hash_table_remove (other, key);
}

static void add_array (JsonObject *year_obj, const char *member, GHashTable *target, GHashTable *other)
{
    JsonNode *node;
    JsonArray *array;

    if (!json_object_has_member (year_obj, member))
        return;
    node = json_object_get_member (year_obj, member);
    if (!JSON_NODE_HOLDS_ARRAY (node))
        return;
    array = json_node_get_array (node);
    for (guint i = 0; i < json_array_get_length (array); i++) {
        JsonNode *element = json_array_get_element (array, i);
        if (JSON_NODE_HOLDS_VALUE (element) && json_node_get_value_type (element) == G_TYPE_STRING)
            add_date (json_node_get_string (element), target, other);
    }
}

static gboolean parse_payload (const char *data, gsize length, gboolean replace, GError **error)
{
    JsonParser *parser;
    JsonNode *root;
    JsonObject *object;
    JsonObject *years;
    GList *members;
    gboolean ok = FALSE;

    parser = json_parser_new ();
    if (!json_parser_load_from_data (parser, data, (gssize) length, error)) {
        g_object_unref (parser);
        return FALSE;
    }

    root = json_parser_get_root (parser);
    if (root == NULL || !JSON_NODE_HOLDS_OBJECT (root)) {
        g_set_error (error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "holiday JSON root is not an object");
        g_object_unref (parser);
        return FALSE;
    }
    object = json_node_get_object (root);
    if (!json_object_has_member (object, "years")) {
        g_set_error (error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "holiday JSON has no years object");
        g_object_unref (parser);
        return FALSE;
    }
    years = json_object_get_object_member (object, "years");
    if (years == NULL) {
        g_set_error (error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "holiday JSON years is not an object");
        g_object_unref (parser);
        return FALSE;
    }

    members = json_object_get_members (years);
    for (GList *l = members; l != NULL; l = l->next) {
        const char *year = (const char *) l->data;
        JsonNode *year_node = json_object_get_member (years, year);
        JsonObject *year_obj;

        if (!JSON_NODE_HOLDS_OBJECT (year_node))
            continue;
        year_obj = json_node_get_object (year_node);
        if (replace) {
            clear_year (holiday_dates, year);
            clear_year (workday_dates, year);
        }
        add_array (year_obj, "holidays", holiday_dates, workday_dates);
        add_array (year_obj, "workdays", workday_dates, holiday_dates);
    }
    g_list_free (members);
    ok = TRUE;
    g_object_unref (parser);
    return ok;
}

static void load_override_file (const char *path)
{
    gchar *contents = NULL;
    gsize length = 0;
    GError *error = NULL;

    if (!g_file_get_contents (path, &contents, &length, &error)) {
        if (!g_error_matches (error, G_FILE_ERROR, G_FILE_ERROR_NOENT))
            g_warning ("Failed to read holiday override %s: %s", path, error->message);
        g_clear_error (&error);
        return;
    }
    if (!parse_payload (contents, length, TRUE, &error)) {
        g_warning ("Ignoring invalid holiday override %s: %s", path, error->message);
        g_clear_error (&error);
    }
    g_free (contents);
}

static void ensure_holidays (void)
{
    if (!g_once_init_enter (&holidays_initialized))
        return;

    holiday_dates = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
    workday_dates = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);

    GBytes *bytes = g_resources_lookup_data ("/org/gnome/clocks/holidays.json",
                                             G_RESOURCE_LOOKUP_FLAGS_NONE, NULL);
    if (bytes != NULL) {
        GError *error = NULL;
        if (!parse_payload ((const char *) g_bytes_get_data (bytes, NULL),
                            g_bytes_get_size (bytes), FALSE, &error)) {
            g_warning ("Failed to parse embedded holiday data: %s", error->message);
            g_clear_error (&error);
        }
        g_bytes_unref (bytes);
    } else {
        g_warning ("Embedded holiday data is missing");
    }

    load_override_file ("/etc/gnome-clocks/holidays.json");
    gchar *user_path = g_build_filename (g_get_user_config_dir (), "gnome-clocks", "holidays.json", NULL);
    load_override_file (user_path);
    g_free (user_path);

    g_once_init_leave (&holidays_initialized, 1);
}

gboolean clocks_holidays_is_holiday (gint year, gint month, gint day)
{
    char key[16];

    ensure_holidays ();
    g_snprintf (key, sizeof key, "%04d-%02d-%02d", year, month, day);
    return g_hash_table_contains (holiday_dates, key);
}

gboolean clocks_holidays_is_workday (gint year, gint month, gint day)
{
    char key[16];

    ensure_holidays ();
    g_snprintf (key, sizeof key, "%04d-%02d-%02d", year, month, day);
    return g_hash_table_contains (workday_dates, key);
}
