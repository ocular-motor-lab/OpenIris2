# The standard cameras' profiles (D611, issue 152): infrared cameras of any make that the system reaches without a driver, on the core's source oi.cameras.standard. It has no code
# of its own and gives no components, so it only brings its profiles (PLUGINS-SPEC 22.4), as dpi and other_eyes do. On from the start: they need no camera but the person's.
oi_add_plugin(standard_cameras
  TITLE "Standard cameras"
  DESCRIPTION "Profiles for infrared cameras of any make that the system reaches without a driver (UVC): one camera per eye, one for both eyes, one on one eye"
  ENTRY plugin.cpp
  SOURCES
  ON_AT_FIRST)
