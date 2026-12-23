
if ENABLE_GUI
bin_PROGRAMS = redshift-gtk
endif

localedir = $(datadir)/locale
AM_CPPFLAGS = \
	-DLOCALEDIR=\"$(localedir)\" \
	-DBINDIR=\"$(bindir)\"

redshift_gtk_SOURCES = \
	autostart.c autostart.h \
	controller.c controller.h \
	paths.c paths.h \
	redshift-gtk.c \
	statusicon.c statusicon.h

redshift_gtk_CFLAGS = $(GTK_CFLAGS) $(APPINDICATOR_CFLAGS)
redshift_gtk_LDADD = @LIBINTL@ $(GTK_LIBS) $(APPINDICATOR_LIBS)
