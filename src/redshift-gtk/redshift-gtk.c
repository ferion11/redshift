/* redshift-gtk.c -- GUI status icon for Redshift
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
   Copyright (c) 2010  Jon Lund Steffensen <jonlst@gmail.com>
*/

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <signal.h>
#include <stdlib.h>
#include <string.h>

#include <glib-unix.h>
#include <glib/gi18n.h>
#include <gtk/gtk.h>

#include "controller.h"
#include "paths.h"
#include "statusicon.h"


/* Callback for signals to exit. */
static gboolean
on_exit_signal(gpointer user_data)
{
	controller_t *controller = user_data;

	/* The child process has already failed if it is not running and the
	   error message is being shown. */
	if (!controller_is_running(controller)) exit(EXIT_FAILURE);

	controller_terminate(controller);
	return G_SOURCE_CONTINUE;
}

/* Callback for signal to toggle, which is passed on to redshift. */
static gboolean
on_toggle_signal(gpointer user_data)
{
	controller_toggle(user_data);
	return G_SOURCE_CONTINUE;
}

int
main(int argc, char *argv[])
{
#ifdef ENABLE_NLS
	bindtextdomain(PACKAGE, paths_get_localedir());
	bind_textdomain_codeset(PACKAGE, "UTF-8");
	textdomain(PACKAGE);
#endif

	/* The program can have another file name in an AppImage. */
	g_set_prgname("redshift-gtk");

	gboolean have_display = gtk_init_check(&argc, &argv);

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-h") == 0 ||
		    strcmp(argv[i], "--help") == 0) {
			g_print("%s\n", _("Please run `redshift -h` for help"
					  " output."));
			return EXIT_FAILURE;
		}
	}

	if (!have_display) {
		g_printerr("Unable to open display.\n");
		return EXIT_FAILURE;
	}

	/* Start redshift with the same arguments. */
	GError *error = NULL;
	controller_t *controller = controller_new(&argv[1], &error);
	if (controller == NULL) {
		g_printerr("Failed to run Redshift: %s\n", error->message);
		g_error_free(error);
		return EXIT_FAILURE;
	}

	g_unix_signal_add(SIGTERM, on_exit_signal, controller);
	g_unix_signal_add(SIGINT, on_exit_signal, controller);
	g_unix_signal_add(SIGUSR1, on_toggle_signal, controller);

	status_icon_t *icon = status_icon_new(controller);

	/* Runs until the child process has stopped. */
	gtk_main();

	int status = status_icon_get_exit_status(icon);
	status_icon_free(icon);
	controller_free(controller);

	return status;
}
