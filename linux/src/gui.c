/* gui.c - the voidtune-gtk window. It runs as the normal user; changes go through
 * "pkexec voidtune", so only that small command ever runs as root. */
#include "settings.h"
#include "status.h"
#include "style.h"

#include <gtk/gtk.h>
#include <sys/stat.h>

#define COMMAND "/usr/local/bin/voidtune" /* the polkit policy names the same path */
#define MAX_ROWS 8
#define MAX_CARDS 32
#define HISTORY 60 /* two minutes of readings */
#define REFRESH_SECONDS 2
#define SUSPENDED (1 << 16) /* GDK_TOPLEVEL_STATE_SUSPENDED, whose name needs GTK 4.12 */

typedef struct {
    const Setting *setting;
    GtkWidget *control; /* a switch for on and off, otherwise a drop-down */
    GtkWidget *was;
    char choices[MAX_CHOICES][VALUE_SIZE];
    int count;
} SettingRow;

/* The large card of a group that has a use level. */
typedef struct {
    int reading;
    GtkLabel *big;
    GtkWidget *graph;
    double history[HISTORY];
    int filled;
} Gauge;

static struct {
    GtkWidget *window, *stack, *urgent, *gauges, *cards, *info, *settings, *services, *message, *apply, *undo;
    SettingRow rows[MAX_ROWS];
    int row_count;
    Gauge gauge[MAX_CARDS];
    int gauge_count;
    GtkLabel *values[MAX_READINGS];
    GtkProgressBar *levels[MAX_READINGS];
    Status status, shown;
    guint timer;
    bool busy;
} app;

static GtkWidget *label(const char *text, const char *css)
{
    GtkWidget *w = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(w), 0);
    gtk_label_set_wrap(GTK_LABEL(w), TRUE);
    if (css)
        gtk_widget_add_css_class(w, css);
    return w;
}

static GtkWidget *column(int spacing, const char *css)
{
    GtkWidget *w = gtk_box_new(GTK_ORIENTATION_VERTICAL, spacing);
    if (css)
        gtk_widget_add_css_class(w, css);
    return w;
}

static void say(const char *text)
{
    gtk_label_set_text(GTK_LABEL(app.message), text);
}

static void clear(GtkWidget *box)
{
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(box)))
        gtk_widget_unparent(child);
}

/* ---- Overview ---- */

static void draw_graph(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data)
{
    (void)area;
    const Gauge *g = data;
    double step = (double)width / (HISTORY - 1), x = width - step * (g->filled - 1);
    const double red = (PURPLE >> 16) / 255.0, green = (PURPLE >> 8 & 255) / 255.0, blue = (PURPLE & 255) / 255.0;

    cairo_set_source_rgba(cr, 1, 1, 1, 0.12);
    cairo_rectangle(cr, 0, height - 1, width, 1);
    cairo_fill(cr);
    if (g->filled < 2)
        return;
    for (int i = 0; i < g->filled; i++)
        cairo_line_to(cr, x + step * i, (height - 2) * (1 - g->history[i]) + 1);
    cairo_path_t *line = cairo_copy_path(cr);
    cairo_line_to(cr, width, height);
    cairo_line_to(cr, x, height);
    cairo_set_source_rgba(cr, red, green, blue, 0.25);
    cairo_fill(cr);
    cairo_append_path(cr, line);
    cairo_path_destroy(line);
    cairo_set_source_rgb(cr, red, green, blue);
    cairo_set_line_width(cr, 2);
    cairo_stroke(cr);
}

static void update_gauge(Gauge *g)
{
    double level = CLAMP(app.status.readings[g->reading].level, 0, 1);
    if (g->filled == HISTORY)
        memmove(g->history, g->history + 1, sizeof g->history - sizeof g->history[0]);
    else
        g->filled++;
    g->history[g->filled - 1] = level;
    char text[16];
    g_snprintf(text, sizeof text, "%.0f %%", level * 100);
    gtk_label_set_text(g->big, text);
    gtk_widget_queue_draw(g->graph);
}

/* The reading that sums up a group: how busy or how full it is. */
static bool is_gauge(const Reading *r)
{
    return r->level >= 0 && (strcmp(r->label, "Use") == 0 || strcmp(r->label, "Used") == 0);
}

static GtkWidget *add_card(GtkWidget *flow)
{
    GtkWidget *card = column(10, "card"), *child = gtk_flow_box_child_new();
    gtk_flow_box_child_set_child(GTK_FLOW_BOX_CHILD(child), card);
    gtk_widget_set_focusable(child, FALSE);
    gtk_flow_box_insert(GTK_FLOW_BOX(flow), child, -1);
    return card;
}

static void add_gauge(GtkWidget *card, int reading)
{
    Gauge *g = &app.gauge[app.gauge_count];
    *g = (Gauge){ .reading = reading };
    app.gauge_count++;
    GtkWidget *big = label("", "big");
    gtk_widget_add_css_class(big, "numeric");
    g->big = GTK_LABEL(big);
    g->graph = gtk_drawing_area_new();
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(g->graph), 64);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(g->graph), draw_graph, g, NULL);
    gtk_box_append(GTK_BOX(card), big);
    gtk_box_append(GTK_BOX(card), g->graph);
}

static void add_reading(GtkWidget *card, int i)
{
    const Reading *r = &app.status.readings[i];
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    GtkWidget *name = label(r->label, "soft"), *value = label(r->value, "numeric");
    gtk_widget_set_hexpand(name, TRUE);
    gtk_label_set_xalign(GTK_LABEL(value), 1);
    gtk_label_set_justify(GTK_LABEL(value), GTK_JUSTIFY_RIGHT);
    gtk_box_append(GTK_BOX(row), name);
    gtk_box_append(GTK_BOX(row), value);
    gtk_box_append(GTK_BOX(card), row);
    app.values[i] = GTK_LABEL(value);
    if (r->level >= 0) {
        GtkWidget *bar = gtk_progress_bar_new();
        gtk_accessible_update_property(GTK_ACCESSIBLE(bar), GTK_ACCESSIBLE_PROPERTY_LABEL, r->label, -1);
        gtk_box_append(GTK_BOX(card), bar);
        app.levels[i] = GTK_PROGRESS_BAR(bar);
    }
}

static void build_readings(void)
{
    clear(app.gauges);
    clear(app.cards);
    app.gauge_count = 0;
    memset(app.values, 0, sizeof app.values);
    memset(app.levels, 0, sizeof app.levels);
    const Reading *all = app.status.readings;
    for (int i = 0, end; i < app.status.count; i = end) {
        int gauge = -1;
        for (end = i; end < app.status.count && strcmp(all[end].group, all[i].group) == 0; end++)
            if (gauge < 0 && app.gauge_count < MAX_CARDS && is_gauge(&all[end]))
                gauge = end;
        GtkWidget *card = add_card(gauge < 0 ? app.cards : app.gauges);
        if (gauge < 0) {
            gtk_box_append(GTK_BOX(card), label(all[i].group, "card-title"));
        } else {
            /* One line under each title keeps the large numbers level with each other. */
            bool nvidia = g_str_has_prefix(all[i].group, "NVIDIA"), amount = strstr(all[gauge].value, " of ");
            GtkWidget *detail = label(nvidia ? all[i].group : amount ? all[gauge].value : "", "soft");
            gtk_label_set_wrap(GTK_LABEL(detail), FALSE);
            gtk_label_set_ellipsize(GTK_LABEL(detail), PANGO_ELLIPSIZE_END);
            if (amount)
                app.values[gauge] = GTK_LABEL(detail);
            gtk_box_append(GTK_BOX(card), label(nvidia ? "GPU" : all[i].group, "card-title"));
            gtk_box_append(GTK_BOX(card), detail);
            add_gauge(card, gauge);
            if (strcmp(all[i].label, "Model") == 0)
                gtk_label_set_text(GTK_LABEL(detail), all[i].value);
        }
        for (int j = i; j < end; j++)
            if (j != gauge && !(gauge >= 0 && strcmp(all[j].label, "Model") == 0))
                add_reading(card, j);
    }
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

static void show_notes(const Status *st, bool urgent, GtkWidget *target)
{
    GString *text = g_string_new(NULL);
    for (int i = 0; i < st->note_count; i++)
        if (st->notes[i].urgent == urgent)
            g_string_append_printf(text, "%s%s", text->len ? "\n" : "", st->notes[i].text);
    gtk_label_set_text(GTK_LABEL(target), text->str);
    gtk_widget_set_visible(target, text->len > 0);
    g_string_free(text, TRUE);
}

static gboolean refresh(gpointer unused)
{
    (void)unused;
    status_read(&app.status);
    if (!same_layout(&app.status, &app.shown))
        build_readings();
    app.shown = app.status;
    for (int i = 0; i < app.status.count; i++) {
        if (app.values[i])
            gtk_label_set_text(app.values[i], app.status.readings[i].value);
        if (app.levels[i])
            gtk_progress_bar_set_fraction(app.levels[i], CLAMP(app.status.readings[i].level, 0, 1));
    }
    for (int i = 0; i < app.gauge_count; i++)
        update_gauge(&app.gauge[i]);
    show_notes(&app.status, true, app.urgent);
    show_notes(&app.status, false, app.info);
    return G_SOURCE_CONTINUE;
}

/* Reads the hardware only while someone can see the result. */
static void update_timer(void)
{
    GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(app.window));
    int hidden = GDK_TOPLEVEL_STATE_MINIMIZED | SUSPENDED;
    bool wanted = surface && !((int)gdk_toplevel_get_state(GDK_TOPLEVEL(surface)) & hidden)
                  && g_strcmp0(gtk_stack_get_visible_child_name(GTK_STACK(app.stack)), "overview") == 0;
    if (wanted && !app.timer) {
        refresh(NULL);
        app.timer = g_timeout_add_seconds(REFRESH_SECONDS, refresh, NULL);
    } else if (!wanted && app.timer) {
        g_source_remove(app.timer);
        app.timer = 0;
    }
}

/* ---- Tuning ---- */

/* The kernel's own names are short codes, and one is misleading. */
static const char *plain_choice(const SettingRow *r, const char *value)
{
    static const char *const names[][2] = {
        { "performance", "Performance" },     { "powersave", "Power saving" },
        { "powersupersave", "Most power saving" }, { "power", "Power saving" },
        { "balance_performance", "Balanced, faster" }, { "balance_power", "Balanced, cooler" },
        { "balanced", "Balanced" },           { "balanced-performance", "Balanced, faster" },
        { "low-power", "Low power" },         { "quiet", "Quiet" },
        { "cool", "Cool" },                   { "default", "Default" },
        { "schedutil", "Automatic" },         { "always", "Always" },
        { "madvise", "When a program asks" }, { "never", "Never" },
        { "mixed", "different on each core" },
    };
    /* With only these two governors the CPU driver is in active mode, where powersave follows the load:
     * https://docs.kernel.org/admin-guide/pm/intel_pstate.html#active-mode */
    if (strcmp(setting_info(r->setting).id, "governor") == 0 && strcmp(value, "powersave") == 0 && r->count == 2)
        return "Automatic";
    for (size_t i = 0; i < G_N_ELEMENTS(names); i++)
        if (strcmp(value, names[i][0]) == 0)
            return names[i][1];
    return value;
}

static guint row_selected(const SettingRow *r)
{
    if (GTK_IS_SWITCH(r->control))
        return gtk_switch_get_active(GTK_SWITCH(r->control)) ? 0 : 1; /* the choices are "on", "off" */
    return gtk_drop_down_get_selected(GTK_DROP_DOWN(r->control));
}

static bool row_edited(const SettingRow *r, char now[VALUE_SIZE])
{
    guint i = row_selected(r);
    return i < (guint)r->count && setting_current(r->setting, now) && strcmp(now, r->choices[i]) != 0;
}

static void update_buttons(void)
{
    int edited = 0;
    for (int i = 0; i < app.row_count; i++) {
        SettingRow *r = &app.rows[i];
        char now[VALUE_SIZE], text[VALUE_SIZE + 8];
        bool changed = row_edited(r, now);
        edited += changed;
        if (changed) {
            g_snprintf(text, sizeof text, "Now: %s", plain_choice(r, now));
            gtk_label_set_text(GTK_LABEL(r->was), text);
        }
        gtk_widget_set_visible(r->was, changed);
    }
    gtk_widget_set_sensitive(app.apply, edited && !app.busy);
    gtk_widget_set_sensitive(app.undo, settings_changed() && !app.busy);
    gtk_widget_set_sensitive(app.settings, !app.busy);
    char text[64] = "Changes last until you restart the computer.";
    if (edited)
        g_snprintf(text, sizeof text, edited == 1 ? "1 change to apply" : "%d changes to apply", edited);
    say(text);
}

static GtkWidget *make_control(SettingRow *r, const char *now)
{
    if (r->count == 2 && strcmp(r->choices[0], "on") == 0) {
        GtkWidget *w = gtk_switch_new();
        gtk_switch_set_active(GTK_SWITCH(w), strcmp(now, "on") == 0);
        g_signal_connect(w, "notify::active", G_CALLBACK(update_buttons), NULL);
        return w;
    }
    GtkStringList *list = gtk_string_list_new(NULL);
    guint selected = GTK_INVALID_LIST_POSITION;
    for (int i = 0; i < r->count; i++) {
        gtk_string_list_append(list, plain_choice(r, r->choices[i]));
        if (strcmp(r->choices[i], now) == 0)
            selected = (guint)i;
    }
    GtkWidget *w = gtk_drop_down_new(G_LIST_MODEL(list), NULL);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(w), selected);
    gtk_widget_set_size_request(w, 200, -1);
    g_signal_connect(w, "notify::selected", G_CALLBACK(update_buttons), NULL);
    return w;
}

/* Rebuilt after every change, because one setting can change what another one allows. */
static void build_settings(void)
{
    clear(app.settings);
    app.row_count = 0;
    const Setting *s;
    const char *section = "";
    GtkWidget *card = NULL;
    for (int i = 0; app.row_count < MAX_ROWS && (s = setting_at(i)); i++) {
        SettingRow *r = &app.rows[app.row_count++];
        SettingInfo info = setting_info(s);
        char now[VALUE_SIZE] = "";
        r->setting = s;
        r->count = setting_choices(s, r->choices);
        setting_current(s, now);
        r->control = make_control(r, now);
        r->was = label("", "was");
        gtk_widget_set_sensitive(r->control, r->count > 1);
        gtk_widget_set_valign(r->control, GTK_ALIGN_CENTER);
        gtk_accessible_update_property(GTK_ACCESSIBLE(r->control), GTK_ACCESSIBLE_PROPERTY_LABEL, info.name, -1);

        if (strcmp(section, info.section) != 0) {
            section = info.section;
            gtk_box_append(GTK_BOX(app.settings), label(section, "section"));
            card = column(0, "card");
            gtk_widget_add_css_class(card, "settings-list");
            gtk_widget_set_margin_bottom(card, 20);
            gtk_box_append(GTK_BOX(app.settings), card);
        }
        GtkWidget *text = column(4, NULL), *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 24);
        gtk_widget_set_hexpand(text, TRUE);
        gtk_box_append(GTK_BOX(text), label(info.name, "setting-name"));
        GtkWidget *help = label(info.help, "soft");
        gtk_label_set_max_width_chars(GTK_LABEL(help), 56);
        gtk_box_append(GTK_BOX(text), help);
        if (r->count < 2)
            gtk_box_append(GTK_BOX(text), label("Your other settings leave only this choice.", "soft"));
        gtk_box_append(GTK_BOX(text), r->was);
        gtk_widget_add_css_class(row, "setting");
        gtk_box_append(GTK_BOX(row), text);
        gtk_box_append(GTK_BOX(row), r->control);
        gtk_box_append(GTK_BOX(card), row);
    }
    if (app.row_count == 0)
        gtk_box_append(GTK_BOX(app.settings), label("The kernel offers no settings on this machine.", "soft"));
    update_buttons();
}

static void finished(GObject *source, GAsyncResult *result, gpointer unused)
{
    (void)unused;
    GSubprocess *p = G_SUBPROCESS(source);
    GError *error = NULL;
    char *out = NULL, *err = NULL;
    bool ran = g_subprocess_communicate_utf8_finish(p, result, &out, &err, &error);
    app.busy = false;
    build_settings();
    if (!ran) {
        say(error->message);
        g_error_free(error);
    } else {
        /* pkexec returns 126 when the password dialog is closed. */
        int code = g_subprocess_get_if_exited(p) ? g_subprocess_get_exit_status(p) : -1;
        char *problem = g_strstrip(g_strdup(err ? err : ""));
        say(code == 126 ? "Cancelled, nothing was changed."
            : code == 0 ? settings_changed() ? "Applied. It lasts until you restart." : "Everything is back to how it was."
            : *problem  ? problem
                        : "The change failed.");
        g_free(problem);
    }
    g_free(out);
    g_free(err);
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
        say("Install VOIDTUNE first: " COMMAND " is missing or not owned by root.");
        return;
    }
    GError *error = NULL;
    GSubprocess *p = g_subprocess_newv(args, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE, &error);
    if (!p) {
        say(error->message);
        g_error_free(error);
        return;
    }
    app.busy = true;
    update_buttons();
    say("Waiting for your password");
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
        char now[VALUE_SIZE];
        if (!row_edited(r, now))
            continue;
        g_snprintf(pairs[i], sizeof pairs[i], "%s=%s", setting_info(r->setting).id,
                   r->choices[row_selected(r)]);
        args[n++] = pairs[i];
    }
    run(args);
}

static void on_undo(void)
{
    run((const char *const[]){ "pkexec", COMMAND, "undo", NULL });
}

/* ---- Window ---- */

static void page_changed(void)
{
    update_timer();
    if (strcmp(gtk_stack_get_visible_child_name(GTK_STACK(app.stack)), "tuning") != 0)
        return;
    static Status st;
    st.note_count = 0;
    status_note_services(&st);
    show_notes(&st, false, app.services);
}

static void draw_mark(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer unused)
{
    (void)area, (void)unused;
    double x = width / 2.0, y = height / 2.0, r = MIN(x, y) - 2;
    cairo_move_to(cr, x, y - r);
    cairo_line_to(cr, x + r, y);
    cairo_line_to(cr, x, y + r);
    cairo_line_to(cr, x - r, y);
    cairo_close_path(cr);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 0.61, 0.38, 0.93);
    cairo_set_line_width(cr, 2.5);
    cairo_stroke(cr);
}

static GtkWidget *make_header(void)
{
    GtkWidget *bar = gtk_header_bar_new(), *brand = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *mark = gtk_drawing_area_new(), *pages = gtk_stack_switcher_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(mark), 26);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(mark), 26);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(mark), draw_mark, NULL, NULL);
    gtk_widget_set_margin_start(brand, 12);
    gtk_box_append(GTK_BOX(brand), mark);
    gtk_box_append(GTK_BOX(brand), label("VOIDTUNE", "brand"));
    gtk_stack_switcher_set_stack(GTK_STACK_SWITCHER(pages), GTK_STACK(app.stack));
    gtk_header_bar_pack_start(GTK_HEADER_BAR(bar), brand);
    gtk_header_bar_set_title_widget(GTK_HEADER_BAR(bar), pages);
    return bar;
}

static GtkWidget *make_flow(int columns)
{
    GtkWidget *w = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(w), GTK_SELECTION_NONE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(w), TRUE);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(w), (guint)columns);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(w), 16);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(w), 16);
    gtk_widget_set_valign(w, GTK_ALIGN_START);
    return w;
}

static GtkWidget *scrolled(GtkWidget *page)
{
    gtk_widget_set_margin_top(page, 20);
    gtk_widget_set_margin_bottom(page, 28);
    gtk_widget_set_margin_start(page, 24);
    gtk_widget_set_margin_end(page, 24);
    GtkWidget *w = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(w), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(w), page);
    gtk_widget_set_vexpand(w, TRUE);
    return w;
}

static GtkWidget *make_overview(void)
{
    GtkWidget *page = column(16, NULL);
    app.urgent = label("", "warning-note");
    app.gauges = make_flow(3);
    app.cards = make_flow(5);
    app.info = label("", "soft");
    gtk_box_append(GTK_BOX(page), app.urgent);
    gtk_box_append(GTK_BOX(page), app.gauges);
    gtk_box_append(GTK_BOX(page), app.cards);
    gtk_box_append(GTK_BOX(page), app.info);
    return scrolled(page);
}

static GtkWidget *make_tuning(void)
{
    GtkWidget *page = column(12, NULL), *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12), *all = column(0, NULL);
    app.services = label("", "plain-note");
    app.settings = column(12, NULL);
    gtk_widget_set_size_request(app.settings, 600, -1); /* older GTK would wrap the text into a thin column */
    gtk_widget_set_halign(page, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(page), app.services);
    gtk_box_append(GTK_BOX(page), app.settings);

    app.message = label("", NULL);
    app.undo = gtk_button_new_with_label("Undo all");
    app.apply = gtk_button_new_with_label("Apply");
    gtk_widget_set_hexpand(app.message, TRUE);
    gtk_widget_add_css_class(app.apply, "suggested-action");
    gtk_widget_add_css_class(bar, "bar");
    g_signal_connect(app.apply, "clicked", G_CALLBACK(on_apply), NULL);
    g_signal_connect(app.undo, "clicked", G_CALLBACK(on_undo), NULL);
    gtk_box_append(GTK_BOX(bar), app.message);
    gtk_box_append(GTK_BOX(bar), app.undo);
    gtk_box_append(GTK_BOX(bar), app.apply);
    gtk_box_append(GTK_BOX(all), scrolled(page));
    gtk_box_append(GTK_BOX(all), bar);
    return all;
}

/* The window has its own dark look, except for people who chose a high contrast theme. */
static void load_style(void)
{
    GtkSettings *settings = gtk_settings_get_default();
    char *theme = NULL;
    g_object_get(settings, "gtk-theme-name", &theme, NULL);
    bool contrast = theme && g_str_has_prefix(theme, "HighContrast");
    g_free(theme);
    if (contrast)
        return;
    g_object_set(settings, "gtk-theme-name", "Default", NULL);
    /* Newer GTK has its own property for dark mode and warns about the old one. */
    GParamSpec *scheme = g_object_class_find_property(G_OBJECT_GET_CLASS(settings), "gtk-interface-color-scheme");
    GEnumValue *dark = scheme ? g_enum_get_value_by_nick(G_PARAM_SPEC_ENUM(scheme)->enum_class, "dark") : NULL;
    if (dark)
        g_object_set(settings, "gtk-interface-color-scheme", dark->value, NULL);
    else
        g_object_set(settings, "gtk-application-prefer-dark-theme", TRUE, NULL);
    GtkCssProvider *css = gtk_css_provider_new();
    /* Replaced in GTK 4.12 by a function that older distributions don't have. */
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    gtk_css_provider_load_from_data(css, style, -1);
    G_GNUC_END_IGNORE_DEPRECATIONS
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
}

static void activate(GtkApplication *gtk)
{
    if (app.window) {
        gtk_window_present(GTK_WINDOW(app.window));
        return;
    }
    load_style();
    app.window = gtk_application_window_new(gtk);
    gtk_window_set_title(GTK_WINDOW(app.window), "VOIDTUNE");
    gtk_window_set_icon_name(GTK_WINDOW(app.window), "io.github.otzpt.voidtune");
    gtk_window_set_default_size(GTK_WINDOW(app.window), 1000, 760);
    app.stack = gtk_stack_new();
    gtk_stack_add_titled(GTK_STACK(app.stack), make_overview(), "overview", "Overview");
    gtk_stack_add_titled(GTK_STACK(app.stack), make_tuning(), "tuning", "Tuning");
    g_signal_connect(app.stack, "notify::visible-child", G_CALLBACK(page_changed), NULL);
    gtk_window_set_titlebar(GTK_WINDOW(app.window), make_header());
    gtk_window_set_child(GTK_WINDOW(app.window), app.stack);
    build_settings();
    gtk_widget_realize(app.window);
    g_signal_connect(gtk_native_get_surface(GTK_NATIVE(app.window)), "notify::state", G_CALLBACK(update_timer), NULL);
    update_timer();
    gtk_window_present(GTK_WINDOW(app.window));
}

int main(int argc, char **argv)
{
    /* Drawing this simple window on the GPU takes about 100 MB more memory and twice the CPU time. */
    g_setenv("GSK_RENDERER", "cairo", FALSE);
    /* 0 is the default flags; the named constant needs a newer GLib than Ubuntu 22.04 has. */
    GtkApplication *gtk = gtk_application_new("io.github.otzpt.voidtune", (GApplicationFlags)0);
    g_signal_connect(gtk, "activate", G_CALLBACK(activate), NULL);
    int code = g_application_run(G_APPLICATION(gtk), argc, argv);
    g_object_unref(gtk);
    return code;
}
