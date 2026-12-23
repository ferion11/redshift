/* autostart.h -- Desktop autostart setting header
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

#ifndef REDSHIFT_GTK_AUTOSTART_H
#define REDSHIFT_GTK_AUTOSTART_H

#include <glib.h>

gboolean autostart_is_supported(void);
gboolean autostart_get(void);
gboolean autostart_set(gboolean active, GError **error);

#endif /* ! REDSHIFT_GTK_AUTOSTART_H */
