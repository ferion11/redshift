/* statusicon.c -- GUI status icon source
   This file is part of Redshift.

   Redshift is free software: you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.

   Redshift is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with Redshift.  If not, see <http://www.gnu.org/licenses/>.

   Based on the Python implementation:
   Copyright (c) 2013-2017  Jon Lund Steffensen <jonlst@gmail.com>
*/

/* The status icon is shown using Ayatana AppIndicator if support for it was
   enabled at compile time. Otherwise, a GTK status icon is used. */

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <stdlib.h>

/* GtkStatusIcon is deprecated but has no replacement in GTK. */
#define GDK_DISABLE_DEPRECATION_WARNINGS

#include <glib/gi18n.h>
#include <gtk/gtk.h>

#ifdef ENABLE_APPINDICATOR
# include <libayatana-appindicator/app-indicator.h>
#endif

#include "autostart.h"
#include "controller.h"
#include "paths.h"
#include "statusicon.h"

#define ICON_ON   "redshift-status-on"
#define ICON_OFF  "redshift-status-off"


struct status_icon {
	controller_t *controller;
	int exit_status;
	guint suspend_timer;

#ifdef ENABLE_APPINDICATOR
	AppIndicator *indicator;
#else
	GtkStatusIcon *status_icon;
#endif

	GtkWidget *menu;
	GtkWidget *toggle_item;

	GtkWidget *info_window;
	GtkWidget *status_label;
	GtkWidget *location_label;
	GtkWidget *temperature_label;
	GtkWidget *period_label;
};

/* Choices in the menu for suspending. */
static const struct {
	int minutes;
	const char *label;
} suspend_choices[] = {
	{ 30, N_("30 minutes") },
	{ 60, N_("1 hour") },
	{ 120, N_("2 hours") },
	{ 240, N_("4 hours") },
	{ 480, N_("8 hours") }
};


/* Update the icon according to the state of the controller. */
static void
update_icon(status_icon_t *icon)
{
	const char *name = controller_get_inhibited(icon->controller) ?
		ICON_OFF : ICON_ON;

	/* Prefer the symbolic icon if the theme has one. */
	char *symbolic = g_strconcat(name, "-symbolic", NULL);
	if (gtk_icon_theme_has_icon(gtk_icon_theme_get_default(), symbolic)) {
		name = symbolic;
	}

#ifdef ENABLE_APPINDICATOR
	app_indicator_set_icon_full(icon->indicator, name, "Redshift");
#else
	gtk_status_icon_set_from_icon_name(icon->status_icon, name);
#endif

	g_free(symbolic);
}

/* Update the tooltip of the icon. Not supported by AppIndicator. */
static void
update_tooltip(status_icon_t *icon)
{
#ifndef ENABLE_APPINDICATOR
	char *text = g_strdup_printf(
		"%s: %dK, %s: %s",
		_("Color temperature"),
		controller_get_temperature(icon->controller),
		_("Period"), controller_get_period(icon->controller));
	gtk_status_icon_set_tooltip_text(icon->status_icon, text);
	g_free(text);
#endif
}

/* Set label to a title in bold followed by the value. */
static void
set_info_label(GtkWidget *label, const char *title, const char *value)
{
	char *markup = g_markup_printf_escaped("<b>%s:</b> %s", title, value);
	gtk_label_set_markup(GTK_LABEL(label), markup);
	g_free(markup);
}

/* Update interface from the state of the controller. */
static void
update_inhibited(gpointer user_data)
{
	status_icon_t *icon = user_data;
	gboolean inhibited = controller_get_inhibited(icon->controller);

	update_icon(icon);
	gtk_check_menu_item_set_active(
		GTK_CHECK_MENU_ITEM(icon->toggle_item), !inhibited);

	/* TRANSLATORS: `{}' is replaced by the status (Enabled or
	   Disabled). */
	char **parts = g_strsplit(_("<b>Status:</b> {}"), "{}", 2);
	char *markup = g_strjoinv(
		inhibited ? _("Disabled") : _("Enabled"), parts);
	gtk_label_set_markup(GTK_LABEL(icon->status_label), markup);
	g_free(markup);
	g_strfreev(parts);
}

static void
update_temperature(gpointer user_data)
{
	status_icon_t *icon = user_data;

	char *value = g_strdup_printf(
		"%dK", controller_get_temperature(icon->controller));
	set_info_label(icon->temperature_label, _("Color temperature"), value);
	g_free(value);

	update_tooltip(icon);
}

static void
update_period(gpointer user_data)
{
	status_icon_t *icon = user_data;

	set_info_label(icon->period_label, _("Period"),
		       controller_get_period(icon->controller));
	update_tooltip(icon);
}

static void
update_location(gpointer user_data)
{
	status_icon_t *icon = user_data;

	double lat, lon;
	controller_get_location(icon->controller, &lat, &lon);

	/* Do not use a decimal comma since the coordinates are separated by
	   comma. */
	char lat_str[G_ASCII_DTOSTR_BUF_SIZE];
	char lon_str[G_ASCII_DTOSTR_BUF_SIZE];
	g_ascii_formatd(lat_str, sizeof(lat_str), "%.2f", lat);
	g_ascii_formatd(lon_str, sizeof(lon_str), "%.2f", lon);

	char *value = g_strdup_printf("%s, %s", lat_str, lon_str);
	set_info_label(icon->location_label, _("Location"), value);
	g_free(value);
}

/* Callback when the child process has stopped. */
static void
on_controller_stopped(const char *errors, gpointer user_data)
{
	status_icon_t *icon = user_data;

	if (errors != NULL) {
		icon->exit_status = EXIT_FAILURE;

		GtkWidget *dialog = gtk_message_dialog_new(
			NULL, GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR,
			GTK_BUTTONS_CLOSE, NULL);
		char *markup = g_markup_printf_escaped(
			"<b>Failed to run Redshift</b>\n<i>%s</i>", errors);
		gtk_message_dialog_set_markup(
			GTK_MESSAGE_DIALOG(dialog), markup);
		g_free(markup);

		gtk_dialog_run(GTK_DIALOG(dialog));
		gtk_widget_destroy(dialog);
	}

	gtk_main_quit();
}

static void
remove_suspend_timer(status_icon_t *icon)
{
	if (icon->suspend_timer != 0) g_source_remove(icon->suspend_timer);
	icon->suspend_timer = 0;
}

/* Callback to reenable redshift when the suspend timer expires. */
static gboolean
on_suspend_expired(gpointer user_data)
{
	status_icon_t *icon = user_data;

	icon->suspend_timer = 0;
	controller_set_inhibited(icon->controller, FALSE);

	return G_SOURCE_REMOVE;
}

/* Callback when a choice in the suspend menu is activated. If redshift was
   already disabled it is still reenabled when the timer expires. */
static void
on_suspend_activate(GtkMenuItem *item, gpointer user_data)
{
	status_icon_t *icon = user_data;
	int minutes = GPOINTER_TO_INT(
		g_object_get_data(G_OBJECT(item), "minutes"));

	controller_set_inhibited(icon->controller, TRUE);

	remove_suspend_timer(icon);
	icon->suspend_timer = g_timeout_add_seconds(
		minutes * 60, on_suspend_expired, icon);
}

/* Callback when the toggle item is activated. This also happens when the item
   is updated because the state has changed. */
static void
on_toggle_activate(GtkMenuItem *item, gpointer user_data)
{
	status_icon_t *icon = user_data;
	gboolean active = gtk_check_menu_item_get_active(
		GTK_CHECK_MENU_ITEM(item));

	if (active == controller_get_inhibited(icon->controller)) {
		remove_suspend_timer(icon);
		controller_set_inhibited(icon->controller, !active);
	}
}

static void
on_autostart_toggled(GtkCheckMenuItem *item, gpointer user_data)
{
	GError *error = NULL;
	if (!autostart_set(gtk_check_menu_item_get_active(item), &error)) {
		g_printerr("%s\n", error->message);
		g_error_free(error);

		/* Show the actual setting again. */
		g_signal_handlers_block_by_func(
			item, on_autostart_toggled, user_data);
		gtk_check_menu_item_set_active(item, autostart_get());
		g_signal_handlers_unblock_by_func(
			item, on_autostart_toggled, user_data);
	}
}

static void
on_info_activate(GtkMenuItem *item, gpointer user_data)
{
	status_icon_t *icon = user_data;
	gtk_window_present(GTK_WINDOW(icon->info_window));
}

static void
on_quit_activate(GtkMenuItem *item, gpointer user_data)
{
	status_icon_t *icon = user_data;

#ifndef ENABLE_APPINDICATOR
	gtk_status_icon_set_visible(icon->status_icon, FALSE);
#endif
	gtk_widget_hide(icon->info_window);

	/* The main loop is stopped when the child process has exited. */
	controller_terminate(icon->controller);
}

static void
on_icon_theme_changed(GtkIconTheme *theme, gpointer user_data)
{
	update_icon(user_data);
}

#ifndef ENABLE_APPINDICATOR

static void
on_status_icon_activate(GtkStatusIcon *status_icon, gpointer user_data)
{
	status_icon_t *icon = user_data;
	remove_suspend_timer(icon);
	controller_toggle(icon->controller);
}

static void
on_status_icon_popup_menu(GtkStatusIcon *status_icon, guint button,
			  guint activate_time, gpointer user_data)
{
	status_icon_t *icon = user_data;
	gtk_menu_popup(GTK_MENU(icon->menu), NULL, NULL,
		       gtk_status_icon_position_menu, status_icon,
		       button, activate_time);
}

#endif /* ! ENABLE_APPINDICATOR */


/* Append item to menu with a callback for when it is activated. */
static void
append_menu_item(GtkWidget *menu, GtkWidget *item, GCallback callback,
		 status_icon_t *icon)
{
	if (callback != NULL) {
		g_signal_connect(item, "activate", callback, icon);
	}
	gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
}

static GtkWidget *
create_suspend_menu(status_icon_t *icon)
{
	GtkWidget *menu = gtk_menu_new();
	for (int i = 0; i < G_N_ELEMENTS(suspend_choices); i++) {
		GtkWidget *item = gtk_menu_item_new_with_label(
			_(suspend_choices[i].label));
		g_object_set_data(G_OBJECT(item), "minutes",
				  GINT_TO_POINTER(suspend_choices[i].minutes));
		append_menu_item(menu, item, G_CALLBACK(on_suspend_activate),
				 icon);
	}

	return menu;
}

static void
create_menu(status_icon_t *icon)
{
	icon->menu = g_object_ref_sink(gtk_menu_new());

	icon->toggle_item = gtk_check_menu_item_new_with_label(_("Enabled"));
	append_menu_item(icon->menu, icon->toggle_item,
			 G_CALLBACK(on_toggle_activate), icon);

	GtkWidget *suspend_item = gtk_menu_item_new_with_label(
		_("Suspend for"));
	gtk_menu_item_set_submenu(GTK_MENU_ITEM(suspend_item),
				  create_suspend_menu(icon));
	append_menu_item(icon->menu, suspend_item, NULL, icon);

	GtkWidget *autostart_item = gtk_check_menu_item_new_with_label(
		_("Autostart"));
	gtk_check_menu_item_set_active(
		GTK_CHECK_MENU_ITEM(autostart_item), autostart_get());
	gtk_widget_set_sensitive(autostart_item, autostart_is_supported());
	g_signal_connect(autostart_item, "toggled",
			 G_CALLBACK(on_autostart_toggled), icon);
	append_menu_item(icon->menu, autostart_item, NULL, icon);

	append_menu_item(icon->menu, gtk_menu_item_new_with_label(_("Info")),
			 G_CALLBACK(on_info_activate), icon);
	append_menu_item(icon->menu, gtk_menu_item_new_with_label(_("Quit")),
			 G_CALLBACK(on_quit_activate), icon);

	gtk_widget_show_all(icon->menu);
}

/* Create label and add it to the content of the info window. */
static GtkWidget *
create_info_label(GtkWidget *content)
{
	GtkWidget *label = gtk_label_new(NULL);
	gtk_label_set_xalign(GTK_LABEL(label), 0.0);
	g_object_set(label, "margin", 6, NULL);
	gtk_box_pack_start(GTK_BOX(content), label, TRUE, TRUE, 0);
	return label;
}

static void
create_info_window(status_icon_t *icon)
{
	icon->info_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_title(GTK_WINDOW(icon->info_window), _("Info"));
	gtk_window_set_resizable(GTK_WINDOW(icon->info_window), FALSE);
	gtk_container_set_border_width(GTK_CONTAINER(icon->info_window), 6);
	g_signal_connect(icon->info_window, "delete-event",
			 G_CALLBACK(gtk_widget_hide_on_delete), NULL);

	GtkWidget *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_add(GTK_CONTAINER(icon->info_window), content);

	icon->status_label = create_info_label(content);
	icon->location_label = create_info_label(content);
	icon->temperature_label = create_info_label(content);
	icon->period_label = create_info_label(content);

	GtkWidget *close_button = gtk_button_new_with_label(_("Close"));
	g_signal_connect_swapped(close_button, "clicked",
				 G_CALLBACK(gtk_widget_hide),
				 icon->info_window);
	gtk_box_pack_start(GTK_BOX(content), close_button, TRUE, TRUE, 0);

	/* The window itself is not shown until requested. */
	gtk_widget_show_all(content);
}

/* Create the status icon and connect it to the controller. */
status_icon_t *
status_icon_new(controller_t *controller)
{
	status_icon_t *icon = g_new0(status_icon_t, 1);
	icon->controller = controller;
	icon->exit_status = EXIT_SUCCESS;

	create_menu(icon);
	create_info_window(icon);

#ifdef ENABLE_APPINDICATOR
	icon->indicator = app_indicator_new(
		"redshift", ICON_ON,
		APP_INDICATOR_CATEGORY_APPLICATION_STATUS);
	if (paths_get_icondir() != NULL) {
		/* The icons are loaded by the desktop. */
		app_indicator_set_icon_theme_path(
			icon->indicator, paths_get_icondir());
	}
	app_indicator_set_status(icon->indicator, APP_INDICATOR_STATUS_ACTIVE);
	app_indicator_set_menu(icon->indicator, GTK_MENU(icon->menu));
#else
	icon->status_icon = gtk_status_icon_new_from_icon_name(ICON_ON);
	g_signal_connect(icon->status_icon, "activate",
			 G_CALLBACK(on_status_icon_activate), icon);
	g_signal_connect(icon->status_icon, "popup-menu",
			 G_CALLBACK(on_status_icon_popup_menu), icon);
#endif

	g_signal_connect(gtk_icon_theme_get_default(), "changed",
			 G_CALLBACK(on_icon_theme_changed), icon);

	/* Show the initial state and keep it updated. */
	update_inhibited(icon);
	update_temperature(icon);
	update_period(icon);
	update_location(icon);

	const controller_callbacks_t callbacks = {
		.inhibited_changed = update_inhibited,
		.temperature_changed = update_temperature,
		.period_changed = update_period,
		.location_changed = update_location,
		.stopped = on_controller_stopped
	};
	controller_set_callbacks(controller, &callbacks, icon);

	return icon;
}

void
status_icon_free(status_icon_t *icon)
{
	remove_suspend_timer(icon);
	g_signal_handlers_disconnect_by_data(
		gtk_icon_theme_get_default(), icon);

#ifdef ENABLE_APPINDICATOR
	g_object_unref(icon->indicator);
#else
	g_object_unref(icon->status_icon);
#endif
	gtk_widget_destroy(icon->info_window);
	gtk_widget_destroy(icon->menu);
	g_object_unref(icon->menu);
	g_free(icon);
}

/* Return the exit status for the program after the main loop has stopped. */
int
status_icon_get_exit_status(const status_icon_t *icon)
{
	return icon->exit_status;
}
