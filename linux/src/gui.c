/* gui.c - the voidtune-gtk window. It runs as the normal user; changes go through
 * "pkexec voidtune", so only that small command ever runs as root. */
#include "settings.h"
#include "status.h"

#include <gtk/gtk.h>
#include <sys/stat.h>

#define COMMAND "/usr/local/bin/voidtune" /* the polkit policy names the same path */
#define MAX_ROWS 8

typedef struct {
    const Setting *setting;
    GtkDropDown *drop;
    char choices[MAX_CHOICES][VALUE_SIZE];
    int count;
} SettingRow;

static struct {
    GtkWidget *window, *settings, *readings, *notes, *message, *apply, *undo;
    SettingRow rows[MAX_ROWS];
    int row_count;
    GtkLabel *values[MAX_READINGS];
    Status status, shown;
    bool busy;
} app;

static GtkWidget *label(const char *text, const char *css)
{
    GtkWidget *w = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(w), 0);
    gtk_label_set_wrap(GTK_LABEL(w), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(w), 60); /* keeps the page narrow in a wide window */
    if (css)
        gtk_widget_add_css_class(w, css);
    return w;
}

/* The theme's own dim-label style is too faint to read comfortably (below 4.5:1 contrast). */
static GtkWidget *muted(const char *text)
{
    GtkWidget *w = label(text, NULL);
    gtk_widget_set_opacity(w, 0.75);
    return w;
}

static void clear(GtkWidget *box)
{
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(box)))
        gtk_box_remove(GTK_BOX(box), child);
}

static bool row_edited(const SettingRow *r)
{
    char now[VALUE_SIZE];
    guint i = gtk_drop_down_get_selected(r->drop);
    return i < (guint)r->count && setting_current(r->setting, now) && strcmp(now, r->choices[i]) != 0;
}

static void update_buttons(void)
{
    bool edited = false;
    for (int i = 0; i < app.row_count; i++)
        edited |= row_edited(&app.rows[i]);
    gtk_widget_set_sensitive(app.apply, edited && !app.busy);
    gtk_widget_set_sensitive(app.undo, settings_changed() && !app.busy);
    gtk_widget_set_sensitive(app.settings, !app.busy);
}

/* Rebuilt after every change, because one setting can change what another one allows. */
static void build_settings(void)
{
    clear(app.settings);
    app.row_count = 0;
    const Setting *s;
    for (int i = 0; app.row_count < MAX_ROWS && (s = setting_at(i)); i++) {
        SettingRow *r = &app.rows[app.row_count];
        SettingInfo info = setting_info(s);
        char now[VALUE_SIZE] = "";
        r->setting = s;
        r->count = setting_choices(s, r->choices);
        setting_current(s, now);

        GtkStringList *list = gtk_string_list_new(NULL);
        guint selected = GTK_INVALID_LIST_POSITION;
        for (int j = 0; j < r->count; j++) {
            gtk_string_list_append(list, r->choices[j]);
            if (strcmp(r->choices[j], now) == 0)
                selected = (guint)j;
        }
        GtkWidget *drop = gtk_drop_down_new(G_LIST_MODEL(list), NULL);
        r->drop = GTK_DROP_DOWN(drop);
        gtk_drop_down_set_selected(r->drop, selected);
        gtk_widget_set_sensitive(drop, r->count > 1);
        gtk_widget_set_valign(drop, GTK_ALIGN_CENTER);
        gtk_accessible_update_property(GTK_ACCESSIBLE(drop), GTK_ACCESSIBLE_PROPERTY_LABEL, info.name, -1);
        g_signal_connect(drop, "notify::selected", G_CALLBACK(update_buttons), NULL);
        app.row_count++;

        GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
        gtk_widget_set_hexpand(text, TRUE);
        gtk_box_append(GTK_BOX(text), label(info.name, NULL));
        gtk_box_append(GTK_BOX(text), muted(info.help));
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
        gtk_box_append(GTK_BOX(row), text);
        gtk_box_append(GTK_BOX(row), drop);
        gtk_box_append(GTK_BOX(app.settings), row);
    }
    if (app.row_count == 0)
        gtk_box_append(GTK_BOX(app.settings), muted("The kernel offers no CPU settings on this machine."));
    update_buttons();
}

static bool same_layout(const Status *a, const Status *b)
{
    if (a->count != b->count)
        return false;
    for (int i = 0; i < a->count; i++)
        if (strcmp(a->readings[i].group, b->readings[i].group) != 0
            || strcmp(a->readings[i].label, b->readings[i].label) != 0)
            return false;
    return true;
}

static void build_readings(void)
{
    clear(app.readings);
    GtkWidget *grid = NULL;
    int line = 0;
    for (int i = 0; i < app.status.count; i++) {
        const Reading *r = &app.status.readings[i];
        if (i == 0 || strcmp(r->group, app.status.readings[i - 1].group) != 0) {
            gtk_box_append(GTK_BOX(app.readings), label(r->group, "heading"));
            grid = gtk_grid_new();
            gtk_grid_set_column_spacing(GTK_GRID(grid), 16);
            gtk_grid_set_row_spacing(GTK_GRID(grid), 4);
            gtk_widget_set_margin_bottom(grid, 16);
            gtk_box_append(GTK_BOX(app.readings), grid);
            line = 0;
        }
        GtkWidget *name = muted(r->label), *value = label(r->value, "numeric");
        gtk_widget_set_size_request(name, 128, -1);
        gtk_grid_attach(GTK_GRID(grid), name, 0, line, 1, 1);
        gtk_grid_attach(GTK_GRID(grid), value, 1, line++, 1, 1);
        app.values[i] = GTK_LABEL(value);
    }
}

static gboolean refresh(gpointer unused)
{
    (void)unused;
    status_read(&app.status);
    if (same_layout(&app.status, &app.shown)) {
        for (int i = 0; i < app.status.count; i++)
            gtk_label_set_text(app.values[i], app.status.readings[i].value);
    } else {
        build_readings();
    }
    app.shown = app.status;

    GString *notes = g_string_new(NULL);
    for (int i = 0; i < app.status.note_count; i++)
        g_string_append_printf(notes, "%s%s", i ? "\n" : "", app.status.notes[i]);
    gtk_label_set_text(GTK_LABEL(app.notes), notes->str);
    gtk_widget_set_visible(app.notes, notes->len > 0);
    g_string_free(notes, TRUE);
    return G_SOURCE_CONTINUE;
}

static void finished(GObject *source, GAsyncResult *result, gpointer unused)
{
    (void)unused;
    GSubprocess *p = G_SUBPROCESS(source);
    GError *error = NULL;
    char *out = NULL, *err = NULL;
    app.busy = false;
    if (!g_subprocess_communicate_utf8_finish(p, result, &out, &err, &error)) {
        gtk_label_set_text(GTK_LABEL(app.message), error->message);
        g_error_free(error);
    } else {
        /* pkexec returns 126 when the password dialog is closed. */
        int code = g_subprocess_get_if_exited(p) ? g_subprocess_get_exit_status(p) : -1;
        const char *text = code == 126 ? "Cancelled, nothing was changed" : code == 0 ? out : err;
        char *trimmed = g_strstrip(g_strdup(text ? text : ""));
        gtk_label_set_text(GTK_LABEL(app.message), *trimmed ? trimmed : "The change failed");
        g_free(trimmed);
    }
    g_free(out);
    g_free(err);
    build_settings();
}

/* Running a file as root that the user can replace would hand root to any program they run. */
static bool command_is_safe(void)
{
    struct stat st;
    return stat(COMMAND, &st) == 0 && st.st_uid == 0 && !(st.st_mode & (S_IWGRP | S_IWOTH));
}

static void run(const char *const *args)
{
    if (!command_is_safe()) {
        gtk_label_set_text(GTK_LABEL(app.message), "Install VOIDTUNE first: " COMMAND " is missing or not owned by root.");
        return;
    }
    GError *error = NULL;
    GSubprocess *p = g_subprocess_newv(args, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE, &error);
    if (!p) {
        gtk_label_set_text(GTK_LABEL(app.message), error->message);
        g_error_free(error);
        return;
    }
    app.busy = true;
    gtk_label_set_text(GTK_LABEL(app.message), "");
    update_buttons();
    g_subprocess_communicate_utf8_async(p, NULL, NULL, finished, NULL);
    g_object_unref(p);
}

static void on_apply(void)
{
    const char *args[MAX_ROWS + 4] = { "pkexec", COMMAND, "set" };
    char pairs[MAX_ROWS][VALUE_SIZE * 2];
    int n = 3;
    for (int i = 0; i < app.row_count; i++) {
        const SettingRow *r = &app.rows[i];
        if (!row_edited(r))
            continue;
        g_snprintf(pairs[i], sizeof pairs[i], "%s=%s", setting_info(r->setting).id,
                   r->choices[gtk_drop_down_get_selected(r->drop)]);
        args[n++] = pairs[i];
    }
    run(args);
}

static void on_undo(void)
{
    run((const char *const[]){ "pkexec", COMMAND, "undo", NULL });
}

static void activate(GtkApplication *gtk)
{
    if (app.window) {
        gtk_window_present(GTK_WINDOW(app.window));
        return;
    }
    app.window = gtk_application_window_new(gtk);
    gtk_window_set_title(GTK_WINDOW(app.window), "VOIDTUNE");
    gtk_window_set_default_size(GTK_WINDOW(app.window), 600, 760);

    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_widget_set_margin_top(page, 24);
    gtk_widget_set_margin_bottom(page, 24);
    gtk_widget_set_margin_start(page, 24);
    gtk_widget_set_margin_end(page, 24);

    gtk_widget_set_halign(page, GTK_ALIGN_CENTER);

    app.notes = label("", NULL);
    app.settings = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    app.message = label("", NULL);
    app.readings = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    app.apply = gtk_button_new_with_label("Apply");
    app.undo = gtk_button_new_with_label("Undo all changes");
    gtk_widget_add_css_class(app.apply, "suggested-action");
    g_signal_connect(app.apply, "clicked", G_CALLBACK(on_apply), NULL);
    g_signal_connect(app.undo, "clicked", G_CALLBACK(on_undo), NULL);
    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(buttons), app.apply);
    gtk_box_append(GTK_BOX(buttons), app.undo);

    gtk_box_append(GTK_BOX(page), label("Settings", "title-2"));
    gtk_box_append(GTK_BOX(page), muted("Changes last until you restart the computer."));
    gtk_box_append(GTK_BOX(page), app.notes);
    gtk_box_append(GTK_BOX(page), app.settings);
    gtk_box_append(GTK_BOX(page), buttons);
    gtk_box_append(GTK_BOX(page), app.message);
    gtk_box_append(GTK_BOX(page), label("Hardware", "title-2"));
    gtk_box_append(GTK_BOX(page), app.readings);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), page);
    gtk_window_set_child(GTK_WINDOW(app.window), scroll);

    build_settings();
    refresh(NULL);
    g_timeout_add_seconds(2, refresh, NULL);
    gtk_window_present(GTK_WINDOW(app.window));
}

int main(int argc, char **argv)
{
    /* 0 is the default flags; the named constant needs a newer GLib than Ubuntu 22.04 has. */
    GtkApplication *gtk = gtk_application_new("io.github.otzpt.voidtune", (GApplicationFlags)0);
    g_signal_connect(gtk, "activate", G_CALLBACK(activate), NULL);
    int code = g_application_run(G_APPLICATION(gtk), argc, argv);
    g_object_unref(gtk);
    return code;
}
