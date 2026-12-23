/* controller.c -- Redshift child process controller source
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

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <gio/gio.h>
#include <gio/gunixinputstream.h>
#include <glib-unix.h>

#include "controller.h"
#include "paths.h"

/* Only the end of the error output is kept, since the child process (and its
   hooks) can run for a long time. */
#define MAX_ERRORS_LENGTH  8192

/* Longest line that is accepted from the child process. */
#define MAX_LINE_LENGTH  4096


/* Output stream of the child process. */
typedef struct {
	int fd;
	guint source_id;
	GString *buffer;
} child_output_t;

struct controller {
	GSubprocess *process;
	child_output_t out;
	child_output_t err;

	gboolean running;
	gboolean inhibited;
	int temperature;
	char *period;
	double lat;
	double lon;

	controller_callbacks_t callbacks;
	gpointer user_data;
};


/* Parse coordinate like `42.0 N' or `91.5 W'. The end of the coordinate is
   stored in end. */
static gboolean
parse_coordinate(const char *str, const char **end, double *value)
{
	char *tail;
	double v = g_ascii_strtod(str, &tail);
	if (tail == str || tail[0] != ' ') return FALSE;

	switch (tail[1]) {
	case 'N':
	case 'E':
		*value = v;
		break;
	case 'S':
	case 'W':
		*value = -v;
		break;
	default:
		return FALSE;
	}

	*end = tail + 2;
	return TRUE;
}

/* Parse location like `42.0 N, 91.5 W'. */
static gboolean
parse_location(const char *str, double *lat, double *lon)
{
	const char *end;
	if (!parse_coordinate(str, &end, lat)) return FALSE;
	if (!g_str_has_prefix(end, ", ")) return FALSE;
	return parse_coordinate(end + 2, &end, lon);
}

/* Update state from a key and value reported by the child process. */
static void
handle_key_change(controller_t *controller, const char *key, const char *value)
{
	const controller_callbacks_t *cb = &controller->callbacks;
	void (*changed)(gpointer user_data) = NULL;

	if (strcmp(key, "Status") == 0) {
		gboolean inhibited = strcmp(value, "Enabled") != 0;
		if (inhibited != controller->inhibited) {
			controller->inhibited = inhibited;
			changed = cb->inhibited_changed;
		}
	} else if (strcmp(key, "Color temperature") == 0) {
		int temperature = atoi(value);
		if (temperature != controller->temperature) {
			controller->temperature = temperature;
			changed = cb->temperature_changed;
		}
	} else if (strcmp(key, "Period") == 0) {
		if (strcmp(value, controller->period) != 0) {
			g_free(controller->period);
			controller->period = g_strdup(value);
			changed = cb->period_changed;
		}
	} else if (strcmp(key, "Location") == 0) {
		double lat, lon;
		if (parse_location(value, &lat, &lon) &&
		    (lat != controller->lat || lon != controller->lon)) {
			controller->lat = lat;
			controller->lon = lon;
			changed = cb->location_changed;
		}
	}

	if (changed != NULL) changed(controller->user_data);
}

/* Handle a line like `Key: value' from the child process. */
static void
handle_line(controller_t *controller, char *line)
{
	char *sep = strstr(line, ": ");
	if (sep == NULL) return;

	*sep = '\0';
	handle_key_change(controller, line, sep + 2);
}

/* Handle all complete lines in the output buffer. */
static void
handle_output(controller_t *controller)
{
	GString *buffer = controller->out.buffer;
	char *end;
	while ((end = strchr(buffer->str, '\n')) != NULL) {
		char *line = g_strndup(buffer->str, end - buffer->str);
		g_string_erase(buffer, 0, end - buffer->str + 1);
		handle_line(controller, line);
		g_free(line);
	}

	if (buffer->len > MAX_LINE_LENGTH) g_string_truncate(buffer, 0);
}

/* Read what is currently available from the child process without blocking.
   Returns FALSE if there will be no more data. */
static gboolean
read_available(controller_t *controller, child_output_t *output)
{
	while (TRUE) {
		char data[256];
		ssize_t r = read(output->fd, data, sizeof(data));
		if (r < 0 && errno == EINTR) continue;
		if (r < 0) return errno == EAGAIN || errno == EWOULDBLOCK;
		if (r == 0) return FALSE;

		g_string_append_len(output->buffer, data, r);

		if (output == &controller->out) {
			handle_output(controller);
		} else if (output->buffer->len > MAX_ERRORS_LENGTH) {
			g_string_erase(output->buffer, 0,
				       output->buffer->len -
				       MAX_ERRORS_LENGTH);
		}
	}
}

/* Callback when the child process has new data on stdout or stderr. */
static gboolean
on_output_ready(gint fd, GIOCondition condition, gpointer user_data)
{
	controller_t *controller = user_data;
	child_output_t *output = fd == controller->out.fd ?
		&controller->out : &controller->err;

	if (!read_available(controller, output)) {
		output->source_id = 0;
		return G_SOURCE_REMOVE;
	}

	return G_SOURCE_CONTINUE;
}

static gboolean
child_output_init(controller_t *controller, child_output_t *output,
		  GInputStream *stream, GError **error)
{
	output->buffer = g_string_new(NULL);
	output->fd = g_unix_input_stream_get_fd(G_UNIX_INPUT_STREAM(stream));
	if (!g_unix_set_fd_nonblocking(output->fd, TRUE, error)) return FALSE;

	output->source_id = g_unix_fd_add(
		output->fd, G_IO_IN | G_IO_HUP | G_IO_ERR,
		on_output_ready, controller);
	return TRUE;
}

static void
child_output_stop(child_output_t *output)
{
	if (output->source_id != 0) g_source_remove(output->source_id);
	output->source_id = 0;
}

/* Callback when the child process has exited. */
static void
on_child_exited(GObject *source, GAsyncResult *result, gpointer user_data)
{
	controller_t *controller = user_data;

	g_subprocess_wait_finish(G_SUBPROCESS(source), result, NULL);

	/* Read the remaining output. A hook that is still running may keep
	   stderr open, so do not wait for the end of file. */
	read_available(controller, &controller->out);
	read_available(controller, &controller->err);
	child_output_stop(&controller->out);
	child_output_stop(&controller->err);

	controller->running = FALSE;

	char *errors = NULL;
	if (!g_subprocess_get_successful(controller->process)) {
		errors = g_utf8_make_valid(controller->err.buffer->str,
					   controller->err.buffer->len);
	}

	if (controller->callbacks.stopped != NULL) {
		controller->callbacks.stopped(errors, controller->user_data);
	}
	g_free(errors);
}

/* Start redshift as a child process with the given NULL-terminated list of
   arguments. The option `-v' is added if it is not in the list. */
controller_t *
controller_new(char **args, GError **error)
{
	GPtrArray *argv = g_ptr_array_new();
	g_ptr_array_add(argv, (char *)paths_get_redshift());
	if (!g_strv_contains((const char * const *)args, "-v")) {
		g_ptr_array_add(argv, "-v");
	}
	for (int i = 0; args[i] != NULL; i++) g_ptr_array_add(argv, args[i]);
	g_ptr_array_add(argv, NULL);

	/* Start child process with C locale so we can parse the output. */
	GSubprocessLauncher *launcher = g_subprocess_launcher_new(
		G_SUBPROCESS_FLAGS_STDOUT_PIPE |
		G_SUBPROCESS_FLAGS_STDERR_PIPE);
	const char *locale_vars[] = {
		"LANG", "LANGUAGE", "LC_ALL", "LC_MESSAGES"
	};
	for (int i = 0; i < G_N_ELEMENTS(locale_vars); i++) {
		g_subprocess_launcher_setenv(
			launcher, locale_vars[i], "C", TRUE);
	}

	GSubprocess *process = g_subprocess_launcher_spawnv(
		launcher, (const char * const *)argv->pdata, error);
	g_object_unref(launcher);
	g_ptr_array_free(argv, TRUE);
	if (process == NULL) return NULL;

	controller_t *controller = g_new0(controller_t, 1);
	controller->process = process;
	controller->running = TRUE;
	controller->period = g_strdup("Unknown");

	if (!child_output_init(controller, &controller->out,
			       g_subprocess_get_stdout_pipe(process), error) ||
	    !child_output_init(controller, &controller->err,
			       g_subprocess_get_stderr_pipe(process), error)) {
		controller_terminate(controller);
		controller_free(controller);
		return NULL;
	}

	g_subprocess_wait_async(process, NULL, on_child_exited, controller);

	return controller;
}

/* Free controller. Must only be used when the child process has stopped. */
void
controller_free(controller_t *controller)
{
	child_output_stop(&controller->out);
	child_output_stop(&controller->err);
	if (controller->out.buffer != NULL) {
		g_string_free(controller->out.buffer, TRUE);
	}
	if (controller->err.buffer != NULL) {
		g_string_free(controller->err.buffer, TRUE);
	}

	g_object_unref(controller->process);
	g_free(controller->period);
	g_free(controller);
}

void
controller_set_callbacks(controller_t *controller,
			 const controller_callbacks_t *callbacks,
			 gpointer user_data)
{
	controller->callbacks = *callbacks;
	controller->user_data = user_data;
}

gboolean
controller_is_running(const controller_t *controller)
{
	return controller->running;
}

gboolean
controller_get_inhibited(const controller_t *controller)
{
	return controller->inhibited;
}

int
controller_get_temperature(const controller_t *controller)
{
	return controller->temperature;
}

const char *
controller_get_period(const controller_t *controller)
{
	return controller->period;
}

void
controller_get_location(const controller_t *controller,
			double *lat, double *lon)
{
	*lat = controller->lat;
	*lon = controller->lon;
}

/* Request that redshift is inhibited (disabled) or not. The state changes
   when the child process reports it. */
void
controller_set_inhibited(controller_t *controller, gboolean inhibited)
{
	if (inhibited != controller->inhibited) controller_toggle(controller);
}

/* Request that the child process toggles between enabled and disabled. */
void
controller_toggle(controller_t *controller)
{
	g_subprocess_send_signal(controller->process, SIGUSR1);
}

/* Request that the child process restores the screen and exits. */
void
controller_terminate(controller_t *controller)
{
	g_subprocess_send_signal(controller->process, SIGINT);
}
