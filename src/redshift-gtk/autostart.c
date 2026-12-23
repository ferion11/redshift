/* autostart.c -- Desktop autostart setting source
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
   Copyright (c) 2010  Francesco Marella <francesco.marella@gmail.com>
   Copyright (c) 2011  Jon Lund Steffensen <jonlst@gmail.com>
*/

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <glib.h>
#include <glib/gstdio.h>

#include "autostart.h"
#include "paths.h"

#define REDSHIFT_DESKTOP  "redshift-gtk.desktop"

/* Keys to set when enabling/disabling autostart. Only the first one is checked
   when reading the setting. */
#define KEY_HIDDEN         "Hidden"
#define KEY_GNOME_ENABLED  "X-GNOME-Autostart-enabled"


/* Return path of the autostart file of the user. */
static char *
get_autostart_path(void)
{
	return g_build_filename(g_get_user_config_dir(), "autostart",
				REDSHIFT_DESKTOP, NULL);
}

/* Load the autostart file of the user or, if there is none, the installed
   desktop file. */
static GKeyFile *
load_desktop_file(const char *autostart_path, GError **error)
{
	const GKeyFileFlags flags =
		G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS;
	GKeyFile *file = g_key_file_new();
	gboolean r;

	if (g_file_test(autostart_path, G_FILE_TEST_EXISTS)) {
		r = g_key_file_load_from_file(
			file, autostart_path, flags, error);
	} else {
		r = g_key_file_load_from_data_dirs(
			file, "applications/" REDSHIFT_DESKTOP, NULL,
			flags, error);
	}

	if (!r) {
		g_key_file_free(file);
		return NULL;
	}

	return file;
}

/* Set the command of the desktop file to the given program. */
static void
set_command(GKeyFile *file, const char *program)
{
	/* Quote the argument as defined by the desktop entry specification. */
	GString *command = g_string_new("\"");
	for (const char *c = program; *c != '\0'; c++) {
		if (strchr("\"`$\\", *c) != NULL) {
			g_string_append_c(command, '\\');
		} else if (*c == '%') {
			g_string_append_c(command, '%');
		}
		g_string_append_c(command, *c);
	}
	g_string_append_c(command, '"');

	g_key_file_set_string(file, G_KEY_FILE_DESKTOP_GROUP,
			      G_KEY_FILE_DESKTOP_KEY_EXEC, command->str);
	g_string_free(command, TRUE);
}

/* Return whether the autostart setting can be changed. */
gboolean
autostart_is_supported(void)
{
	char *path = get_autostart_path();
	GKeyFile *file = load_desktop_file(path, NULL);
	g_free(path);

	if (file == NULL) return FALSE;
	g_key_file_free(file);
	return TRUE;
}

/* Return whether autostart is enabled. */
gboolean
autostart_get(void)
{
	gboolean active = FALSE;
	char *path = get_autostart_path();

	GKeyFile *file = g_key_file_new();
	if (g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, NULL)) {
		/* The file is not hidden if the key is missing. */
		active = !g_key_file_get_boolean(
			file, G_KEY_FILE_DESKTOP_GROUP, KEY_HIDDEN, NULL);
	}

	g_key_file_free(file);
	g_free(path);

	return active;
}

/* Enable or disable autostart. */
gboolean
autostart_set(gboolean active, GError **error)
{
	char *path = get_autostart_path();
	GKeyFile *file = load_desktop_file(path, error);
	if (file == NULL) {
		g_free(path);
		return FALSE;
	}

	g_key_file_set_boolean(file, G_KEY_FILE_DESKTOP_GROUP,
			       KEY_HIDDEN, !active);
	g_key_file_set_boolean(file, G_KEY_FILE_DESKTOP_GROUP,
			       KEY_GNOME_ENABLED, active);

	/* An AppImage is not installed so its path has to be used. */
	char *appimage = paths_get_appimage();
	if (appimage != NULL) set_command(file, appimage);
	g_free(appimage);

	char *dir = g_path_get_dirname(path);
	gboolean r = g_mkdir_with_parents(dir, 0700) == 0;
	if (!r) {
		int saved_errno = errno;
		g_set_error(error, G_FILE_ERROR,
			    g_file_error_from_errno(saved_errno),
			    "%s: %s", dir, g_strerror(saved_errno));
	} else {
		/* The file is replaced when saving. If it is a symbolic link,
		   replace the target and not the link. */
		char *target = realpath(path, NULL);
		r = g_key_file_save_to_file(
			file, target != NULL ? target : path, error);
		free(target);
	}

	g_free(dir);
	g_key_file_free(file);
	g_free(path);

	return r;
}
