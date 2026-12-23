/* statusicon.h -- GUI status icon header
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

#ifndef REDSHIFT_GTK_STATUSICON_H
#define REDSHIFT_GTK_STATUSICON_H

#include "controller.h"

typedef struct status_icon status_icon_t;

status_icon_t *status_icon_new(controller_t *controller);
void status_icon_free(status_icon_t *icon);
int status_icon_get_exit_status(const status_icon_t *icon);

#endif /* ! REDSHIFT_GTK_STATUSICON_H */
