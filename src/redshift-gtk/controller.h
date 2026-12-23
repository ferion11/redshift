/* controller.h -- Redshift child process controller header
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

#ifndef REDSHIFT_GTK_CONTROLLER_H
#define REDSHIFT_GTK_CONTROLLER_H

#include <glib.h>

typedef struct controller controller_t;

/* Functions called by the controller when the state of the child process
   changes. The new state can be read using the functions below. */
typedef struct {
	void (*inhibited_changed)(gpointer user_data);
	void (*temperature_changed)(gpointer user_data);
	void (*period_changed)(gpointer user_data);
	void (*location_changed)(gpointer user_data);

	/* Child process exited. If it failed, errors is the output that it
	   wrote to stderr, otherwise it is NULL. */
	void (*stopped)(const char *errors, gpointer user_data);
} controller_callbacks_t;

controller_t *controller_new(char **args, GError **error);
void controller_free(controller_t *controller);
void controller_set_callbacks(controller_t *controller,
			      const controller_callbacks_t *callbacks,
			      gpointer user_data);

gboolean controller_is_running(const controller_t *controller);
gboolean controller_get_inhibited(const controller_t *controller);
int controller_get_temperature(const controller_t *controller);
const char *controller_get_period(const controller_t *controller);
void controller_get_location(const controller_t *controller,
			     double *lat, double *lon);

void controller_set_inhibited(controller_t *controller, gboolean inhibited);
void controller_toggle(controller_t *controller);
void controller_terminate(controller_t *controller);

#endif /* ! REDSHIFT_GTK_CONTROLLER_H */
