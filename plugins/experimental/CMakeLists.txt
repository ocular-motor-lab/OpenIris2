# The experimental plugin: the profiles that are not the demo's (D609): the noisy fast synthetic eyes, the rendered eyes with three and five cameras, the simple five
# cameras at 500 Hz. It has no code of its own and gives no components, so it only brings its profiles (PLUGINS-SPEC 22.4), as dpi and other_eyes
# do; the tests that run them stay with the core's. Off until someone turns it on in Settings, Plugins.
oi_add_plugin(experimental
  TITLE "OpenIris 2 experimental"
  DESCRIPTION "Profiles that stretch the core: the rendered eyes with three and five cameras, noisy fast synthetic eyes, and five simple cameras at 500 Hz"
  ENTRY plugin.cpp
  SOURCES)
