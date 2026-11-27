# D176. A profile with a step whose plugin isn't here loads

- **Date:** 2026-11-17
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 21.4](../spec/PLUGINS-SPEC.md#214-where-an-off-plugin-goes)

**A profile with a step whose plugin isn't here loads** ([21.4](../spec/PLUGINS-SPEC.md#214-where-an-off-plugin-goes)), the step kept in place with its settings and connections, not run; tracking doesn't start until it's removed or replaced (the PI: a profile using a step since removed couldn't even be opened to fix it).

From the spec: The PI, 2026-11-17: *"loading the profile is ok, running it is of course not until the issues are solved in the pipeline"*. Before, the whole profile was refused when a step's plugin wasn't here (not in this build, removed since, or off), so it couldn't be opened to fix (commit fce1380). Now the profile loads, the step stays in its place with its settings and connections, saved with the profile unchanged, marked *Not available*, and isn't run; `plugin_problems` says so and tracking doesn't start until it's removed or replaced, or its plugin is turned on (then it runs with the settings kept for it); `pipeline.list` gives such steps as `missing`. A command adding a new step whose plugin isn't here is still refused.
