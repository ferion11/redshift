/* gamma-wl.c -- Wayland gamma adjustment source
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

   Copyright (c) 2015  Giulio Camuffo <giuliocamuffo@gmail.com>
*/

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <wayland-util.h>
#include <fnmatch.h>

#ifndef FNM_EXTMATCH
# define FNM_EXTMATCH 0
#endif

#ifdef ENABLE_NLS
# include <libintl.h>
# define _(s) gettext(s)
#else
# define _(s) s
#endif

#include "gamma-wl.h"
#include "os-compatibility.h"
#include "colorramp.h"

#include "gamma-control-client-protocol.h"

typedef struct {
	struct wl_display *display;
	struct wl_registry *registry;
	struct wl_callback *callback;
	uint32_t gamma_control_manager_id;
	struct zwlr_gamma_control_manager_v1 *gamma_control_manager;
	struct wl_list outputs;
	char *output_name_pattern;
	int num_failed; /* Outputs that failed in the previous adjustment */
} wayland_state_t;

struct output {
	uint32_t global_id;
	struct wl_output *output;
	struct zwlr_gamma_control_v1 *gamma_control;
	uint32_t gamma_size;
	struct wl_list link;
	char *name;
};

static bool output_is_enabled(const wayland_state_t *state, const struct output *output) {
	if (state->output_name_pattern == NULL) {
		return true;
	}
	if (output->name == NULL) {
		return false;
	}
	int match = fnmatch(state->output_name_pattern, output->name, FNM_EXTMATCH);
	if (match == 0) {
		return true;
	}
	return false;
}

static void
output_free(struct output *output)
{
	if (output->gamma_control) {
		zwlr_gamma_control_v1_destroy(output->gamma_control);
	}
	wl_output_destroy(output->output);
	wl_list_remove(&output->link);
	free(output->name);
	free(output);
}

static int
wayland_init(wayland_state_t **state)
{
	/* Initialize state. */
	*state = malloc(sizeof(**state));
	if (*state == NULL) return -1;

	memset(*state, 0, sizeof **state);
	wl_list_init(&(*state)->outputs);
	return 0;
}

static void output_geometry(
	void *data,
	struct wl_output *wl_output,
	int x,
	int y,
	int phy_width,
	int phy_height,
	int subpixel,
	const char *make,
	const char *model,
	int transform
) {
	// noop
}

static void output_mode(
	void *data,
	struct wl_output *wl_output,
	unsigned int flags,
	int width,
	int height,
	int refresh
) {
	// noop
}

static void output_done(void *data, struct wl_output *wl_output) {
	// noop
}

static void output_scale(void *data, struct wl_output *wl_output, int scale) {
	// noop
}

static void output_name(void *data, struct wl_output *wl_output, const char *name) {
	struct output *output = data;
	free(output->name);
	output->name = strdup(name);
}

static void output_description(void *data, struct wl_output *wl_output, const char *description) {
	// noop
}

static const struct wl_output_listener output_listener = {
	.geometry = output_geometry,
	.mode = output_mode,
	.done = output_done,
	.scale = output_scale,
	.name = output_name,
	.description = output_description,
};

static void
registry_global(void *data, struct wl_registry *registry, uint32_t id, const char *interface, uint32_t version)
{
	wayland_state_t *state = data;

	if (strcmp(interface, "zwlr_gamma_control_manager_v1") == 0) {
		if (state->gamma_control_manager) return;
		state->gamma_control_manager_id = id;
		state->gamma_control_manager = wl_registry_bind(registry, id, &zwlr_gamma_control_manager_v1_interface, 1);
	} else if (strcmp(interface, "wl_output") == 0) {
		struct output *output = malloc(sizeof(struct output));
		if (output == NULL) {
			fprintf(stderr, _("Failed to allocate memory\n"));
			return;
		}
		output->name = NULL;
		output->global_id = id;
		/* The name of the output is available from version 4. */
		output->output = wl_registry_bind(registry, id, &wl_output_interface, version < 4 ? version : 4);
		output->gamma_control = NULL;
		output->gamma_size = 0;
		wl_output_add_listener(output->output, &output_listener, output);
		wl_list_insert(&state->outputs, &output->link);
	}
}

static void
registry_global_remove(void *data, struct wl_registry *registry, uint32_t id)
{
	wayland_state_t *state = data;

	if (state->gamma_control_manager && state->gamma_control_manager_id == id) {
		zwlr_gamma_control_manager_v1_destroy(state->gamma_control_manager);
		state->gamma_control_manager = NULL;
		return;
	}

	struct output *output;
	wl_list_for_each(output, &state->outputs, link) {
		if (output->global_id == id) {
			output_free(output);
			return;
		}
	}
}

static const struct wl_registry_listener registry_listener = {
	registry_global,
	registry_global_remove
};

static void
gamma_control_gamma_size(void *data, struct zwlr_gamma_control_v1 *control, uint32_t size)
{
	struct output *output = data;
	output->gamma_size = size;
}

static void
gamma_control_failed(void *data, struct zwlr_gamma_control_v1 *control)
{
        struct output *output = data;
        output->gamma_size = 0;
}


static const struct zwlr_gamma_control_v1_listener gamma_control_listener = {
	gamma_control_gamma_size,
	gamma_control_failed
};

static int
wayland_start(wayland_state_t *state)
{
	state->display = wl_display_connect(NULL);
	if (!state->display) {
		fputs(_("Could not connect to a Wayland compositor.\n"), stderr);
		return -1;
	}
	state->registry = wl_display_get_registry(state->display);

	wl_registry_add_listener(state->registry, &registry_listener, state);

	/* The first roundtrip gets the outputs and the second one their names. */
	if (wl_display_roundtrip(state->display) < 0 ||
	    wl_display_roundtrip(state->display) < 0) {
		fputs(_("The connection to the Wayland compositor failed.\n"), stderr);
		return -1;
	}
	if (!state->gamma_control_manager) {
		fputs(_("The Wayland compositor does not support gamma adjustment"
			" (zwlr_gamma_control_manager_v1).\n"), stderr);
		return -1;
	}

	/* It may still be connected later. */
	int num_enabled = 0;
	struct output *output;
	wl_list_for_each(output, &state->outputs, link) {
		if (output_is_enabled(state, output)) num_enabled += 1;
	}
	if (state->output_name_pattern && num_enabled == 0) {
		fprintf(stderr, _("No output matches `%s'.\n"),
			state->output_name_pattern);
	}

	return 0;
}

static void
wayland_free(wayland_state_t *state)
{
	int ret = 0;
	/* Wait for the sync callback to destroy everything, otherwise
	 * we could destroy the gamma control before gamma has been set */
	while (state->callback && ret >= 0) {
		ret = wl_display_dispatch(state->display);
	}
	if (state->callback) {
		fprintf(stderr, _("The connection to the Wayland compositor failed.\n"));
		wl_callback_destroy(state->callback);
	}

	struct output *output, *tmp;
	wl_list_for_each_safe(output, tmp, &state->outputs, link) {
		output_free(output);
	}

	if (state->gamma_control_manager) {
		zwlr_gamma_control_manager_v1_destroy(state->gamma_control_manager);
	}
	if (state->registry) {
		wl_registry_destroy(state->registry);
	}
	if (state->display) {
		wl_display_disconnect(state->display);
	}

	free(state->output_name_pattern);
	free(state);
}

static void
wayland_print_help(FILE *f)
{
	fputs(_("Adjust gamma ramps with a Wayland compositor."), f);
	fputs("\n\n  output=N\t\t", f);
	fputs(_("only apply to outputs with names matching this pattern"), f);
	fputs("\n", f);
}

static int
wayland_set_option(wayland_state_t *state, const char *key, const char *value)
{
	if (strcasecmp(key, "output") == 0) {
		free(state->output_name_pattern);
		if (!(state->output_name_pattern = strdup(value))) {
			fprintf(stderr, _("Failed to allocate memory\n"));
			return -1;
		}
	} else {
		fprintf(stderr, _("Unknown method parameter: `%s'.\n"), key);
		return -1;
	}
	return 0;
}

static void
callback_done(void *data, struct wl_callback *cb, uint32_t t)
{
	wayland_state_t *state = data;
	state->callback = NULL;
	wl_callback_destroy(cb);
}

static const struct wl_callback_listener callback_listener = {
	callback_done
};

/* The protocol cannot read the current ramps, so preserve is ignored. */
static int
wayland_set_temperature(
	wayland_state_t *state, const color_setting_t *setting, int preserve)
{
	int ret = 0, roundtrip = 0;

	/* We wait for the sync callback to throttle a bit and not send more
	 * requests than the compositor can manage, otherwise we'd get disconnected.
	 * This also allows us to dispatch other incoming events such as
	 * wl_registry.global_remove. */
	while (state->callback && ret >= 0) {
		ret = wl_display_dispatch(state->display);
	}
	if (ret < 0) {
		fprintf(stderr, _("The connection to the Wayland compositor failed.\n"));
		return ret;
	}
	if (!state->gamma_control_manager) {
		fputs(_("The Wayland compositor does not support gamma adjustment"
			" (zwlr_gamma_control_manager_v1).\n"), stderr);
		return -1;
	}

	struct output *output;
	wl_list_for_each(output, &state->outputs, link) {
		if (!output_is_enabled(state, output)) continue;
		/* For some reason, gamma control will be reported as
		 * no longer supported after a tty switch. For this
		 * reason, retry if gamma_size has become 0. */
		if (output->gamma_control && output->gamma_size == 0) {
			zwlr_gamma_control_v1_destroy(output->gamma_control);
			output->gamma_control = NULL;
		}
		if (!output->gamma_control) {
			output->gamma_control = zwlr_gamma_control_manager_v1_get_gamma_control(state->gamma_control_manager, output->output);
			zwlr_gamma_control_v1_add_listener(output->gamma_control, &gamma_control_listener, output);
			roundtrip = 1;
		}
	}
	if (roundtrip && wl_display_roundtrip(state->display) < 0) {
		fputs(_("The connection to the Wayland compositor failed.\n"), stderr);
		return -1;
	}

	int num_enabled = 0;
	int num_failed = 0;
	wl_list_for_each(output, &state->outputs, link) {
		/* Outputs that appeared in the meantime have no gamma control
		 * yet. They are adjusted the next time. */
		if (!output->gamma_control) continue;

		num_enabled += 1;
		if (output->gamma_size == 0 || output->gamma_size > SSIZE_MAX / (3 * sizeof(uint16_t))) {
			num_failed += 1;
			continue;
		}
		ssize_t size = output->gamma_size;
		size_t ramp_bytes = size * sizeof(uint16_t);
		size_t total_bytes = ramp_bytes * 3;

		int fd = os_create_anonymous_file(total_bytes);
		if (fd < 0) {
			perror("os_create_anonymous_file");
			return -1;
		}

		void *ptr = mmap(NULL, total_bytes,
			PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
		if (ptr == MAP_FAILED) {
			perror("mmap");
			close(fd);
			return -1;
		}

		uint16_t *r_gamma = ptr;
		uint16_t *g_gamma = ptr + ramp_bytes;
		uint16_t *b_gamma = ptr + 2 * ramp_bytes;

		/* Initialize gamma ramps to pure state */
		for (int i = 0; i < size; i++) {
			uint16_t value = (double)i / size * (UINT16_MAX+1);
			r_gamma[i] = value;
			g_gamma[i] = value;
			b_gamma[i] = value;
		}

		colorramp_fill(r_gamma, g_gamma, b_gamma, size, setting);
		if (munmap(ptr, total_bytes) == -1) {
			perror("munmap");
			close(fd);
			return -1;
		}

		zwlr_gamma_control_v1_set_gamma(output->gamma_control, fd);
		close(fd);
	}

	/* Do not repeat the message in every adjustment. */
	if (num_failed > 0 && num_failed != state->num_failed) {
		fprintf(stderr, _("Unable to adjust %d of %d outputs: Gamma adjustment"
				  " is not supported or is in use by another program.\n"),
			num_failed, num_enabled);
	}
	state->num_failed = num_failed;

	state->callback = wl_display_sync(state->display);
	wl_callback_add_listener(state->callback, &callback_listener, state);
	wl_display_flush(state->display);

	return 0;
}

static void
wayland_restore(wayland_state_t *state)
{
	/* The compositor should restore the original ramps when the gamma
	 * control is destroyed, but some (e.g. fluxland 2.0.3) keep the last
	 * ones. Set neutral ramps first so the screen does not stay adjusted. */
	if (state->gamma_control_manager &&
	    wl_display_get_error(state->display) == 0) {
		const color_setting_t neutral = {
			NEUTRAL_TEMP, { 1.0, 1.0, 1.0 }, 1.0
		};
		wayland_set_temperature(state, &neutral, 0);
	}

	struct output *output;
	wl_list_for_each(output, &state->outputs, link) {
		if (output->gamma_control) {
			zwlr_gamma_control_v1_destroy(output->gamma_control);
			output->gamma_control = NULL;
		}
	}
	wl_display_flush(state->display);
}

const gamma_method_t wl_gamma_method = {
	"wayland",
	1,
	(gamma_method_init_func *) wayland_init,
	(gamma_method_start_func *) wayland_start,
	(gamma_method_free_func *) wayland_free,
	(gamma_method_print_help_func *) wayland_print_help,
	(gamma_method_set_option_func *) wayland_set_option,
	(gamma_method_restore_func *) wayland_restore,
	(gamma_method_set_temperature_func *) wayland_set_temperature,
};
