/* paths.c -- Installation paths source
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
*/

/* The paths set at compile time are used unless the installation was moved to
   another location, for example when it is packaged as an AppImage. */

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <stdlib.h>
#include <string.h>

#include <glib.h>

#include "paths.h"


/* Return directory of the running program or NULL if it is unknown. */
static char *
get_program_dir(void)
{
	/* Only available on Linux. */
	char *program = g_file_read_link("/proc/self/exe", NULL);
	if (program == NULL) return NULL;

	char *dir = g_path_get_dirname(program);
	g_free(program);
	return dir;
}

/* Return the bin directory of the installation if it was moved, otherwise
   NULL. */
static const char *
get_moved_bindir(void)
{
	static gboolean initialized = FALSE;
	static char *moved_bindir = NULL;

	if (initialized) return moved_bindir;
	initialized = TRUE;

	char *dir = get_program_dir();
	if (dir == NULL) return NULL;

	char *bindir = realpath(BINDIR, NULL);
	char *redshift = g_build_filename(dir, "redshift", NULL);

	/* When running from the build directory there is no redshift program
	   next to this one. */
	if (g_strcmp0(dir, bindir) != 0 &&
	    g_file_test(redshift, G_FILE_TEST_IS_EXECUTABLE) &&
	    !g_file_test(redshift, G_FILE_TEST_IS_DIR)) {
		moved_bindir = g_strdup(dir);
	}

	g_free(redshift);
	free(bindir);
	g_free(dir);

	return moved_bindir;
}

/* Return path of the redshift program. */
const char *
paths_get_redshift(void)
{
	static char *path = NULL;

	if (path == NULL) {
		const char *moved = get_moved_bindir();
		path = g_build_filename(moved != NULL ? moved : BINDIR,
					"redshift", NULL);
	}

	return path;
}

/* Return directory of the translations. */
const char *
paths_get_localedir(void)
{
	static char *path = NULL;

	const char *moved = get_moved_bindir();
	if (moved == NULL) return LOCALEDIR;

	if (path == NULL) {
		path = g_build_filename(moved, "..", "share", "locale", NULL);
	}

	return path;
}

/* Return directory of the icon themes if the desktop is not expected to find
   the icons by itself, otherwise NULL. */
const char *
paths_get_icondir(void)
{
	static char *path = NULL;

	const char *moved = get_moved_bindir();
	if (moved == NULL) return NULL;

	if (path == NULL) {
		char *prefix = g_path_get_dirname(moved);
		path = g_build_filename(prefix, "share", "icons", NULL);
		g_free(prefix);
	}

	return path;
}

/* Return path of the AppImage file if running from one, otherwise NULL. */
char *
paths_get_appimage(void)
{
	const char *appimage = g_getenv("APPIMAGE");
	const char *appdir = g_getenv("APPDIR");
	if (appimage == NULL || appdir == NULL || appdir[0] == '\0') {
		return NULL;
	}

	/* The variables are inherited when this program is started by another
	   AppImage, so check that they belong to this one. */
	char *dir = get_program_dir();
	char *real_appdir = realpath(appdir, NULL);
	gboolean inside = FALSE;
	if (dir != NULL && real_appdir != NULL) {
		size_t len = strlen(real_appdir);
		inside = strncmp(dir, real_appdir, len) == 0 &&
			dir[len] == '/';
	}

	free(real_appdir);
	g_free(dir);

	return inside ? g_strdup(appimage) : NULL;
}
