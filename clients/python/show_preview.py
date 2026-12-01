"""Shows an eye's image from a running OpenIris 2, with what settings' previews draw on it.

    python show_preview.py                                   # the right eye: pupil threshold and the glint search radius
    python show_preview.py --eye left pipeline.pupil.blur
    python show_preview.py --save right.png                  # to a file instead of a window

OpenIris 2 must be tracking (the app, or openiris2-serve and tracking.start). Needs matplotlib.
The previews are drawn as the app draws them while a setting changes (UI-SPEC 8.2), from what the
settings declare (components.describe) and their values (settings.get): nothing here knows the pupil.
"""
import argparse

from openiris2 import OpenIris, Previews, draw_preview


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("settings", nargs="*", default=["pipeline.pupil.threshold", "pipeline.glints.blob.search_radius"],
                        help="settings whose previews to draw (default: the pupil's threshold and the glint search radius)")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=9010)
    parser.add_argument("--eye", default="right", choices=["left", "right"])
    parser.add_argument("--save", help="write the figure to this file instead of showing it")
    args = parser.parse_args()

    import matplotlib
    if args.save:
        matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    with OpenIris(args.host, args.port) as oi:
        previews = Previews(oi)
        with oi.images(rate=2, eyes=[args.eye]) as stream:
            frame = stream.next(timeout=10)
        image = frame[args.eye]
        fig, ax = plt.subplots(figsize=(6, 6 * image.height / image.width))
        ax.imshow(image.array(), cmap="gray", vmin=0, vmax=255, extent=image.extent(), interpolation="nearest")
        for path in args.settings:
            shape = previews.shape(path, image, frame.sample)
            if shape is None:
                print(f"{path} has no preview")
            draw_preview(ax, image, shape)
        title = f"{args.eye} eye, frame {image.frame_number}, camera {image.camera}: " \
                f"({image.x}, {image.y}) {image.width} × {image.height} px"
        ax.set_title(title, fontsize=9)
        ax.set_xlim(image.extent()[:2])
        ax.set_ylim(image.extent()[2:])
        if args.save:
            fig.savefig(args.save, dpi=120, bbox_inches="tight")
            print(f"saved {args.save}")
        else:
            plt.show()


if __name__ == "__main__":
    main()
