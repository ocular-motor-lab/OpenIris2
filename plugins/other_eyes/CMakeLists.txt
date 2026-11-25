# The other-eyes plugin: profiles of realistic rendered eyes of other species (docs/spec/SPECIES-SPEC.md), made from populations/species.json by
# make_profiles.py. It has no code of its own (the core's renderer draws every species) and gives no components, so it only brings its profiles (PLUGINS-SPEC
# 22.4). Off until someone turns it on in Settings, Plugins.
oi_add_plugin(other_eyes
  TITLE "Other eyes"
  DESCRIPTION "Realistic rendered eyes of a rhesus macaque, a marmoset, a cat, a ferret, a mouse and a rat: the species' globe, the human's lids and lashes"
  ENTRY plugin.cpp
  SOURCES
  TESTS tests/test_other_eyes.cpp)
