# D562. The goals on the home page are thumbnails in a grid of three: the rig, the eye model and the pipeline first

- **Date:** 2026-11-30
- **Who:** the PI: "the front page is ugly now, I don't see thumbnails, I see huge images"
- **Spec:** [SPEC 19](../spec/SPEC.md#19-technology)
- **Revises:** [D561](561-the-home-page-shows-the-two-eyes-then-the-rig-eye-model-and-pipeline-large-then-a-picture-for-each-other-goal.md) (point 2: the three large blocks)

## The decision

1. **Every goal is a thumbnail tile,** in one grid of three: a picture over a title and a few lines, the whole tile a link to the page that explains it. The three the PI asked to show more prominently, *any camera and light setup*, *any eye model* and *any tracking and calibration pipeline*, come first, in the order of his email, with the app's Settings window for each. Then the other six, as in D561.
2. **The full-width blocks are gone,** with their style. The movie, the tiles' pictures and the pages they lead to are as in D561.

## Said plainly

- The three are **no larger than the other six**: their prominence is their place at the top of the grid and the pictures being the app's own windows. D561 had made them as wide as the page, which was too much; a size between (a first row larger than the rest) is not built.
- The pictures are the 1280-pixel stills shown about 350 pixels wide, so the text in them is not readable until the page behind the tile is opened.

## Not decided

Whether the first row should be larger than the others; pictures for the three icon tiles.
