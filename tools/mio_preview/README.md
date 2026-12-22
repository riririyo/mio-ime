# Pictures of mio's windows without Windows

Builds はじめに, 月末まとめ and モジレコ with the system Qt 6 and small stand-ins (`stub/`) for the converter,
fills them with made-up data and saves PNGs, light and dark. Not part of the product build.

    apt-get install qt6-base-dev libabsl-dev fonts-noto-cjk imagemagick
    cd tools/mio_preview
    ./build.sh ../../src ./preview      # src folder, output program
    ./shoot.sh ./preview shots          # writes shots/*.png

`MIO_T=<ms>` holds the moving pictures of the tour at one moment. Fonts differ from Windows (Noto instead of
Segoe UI / Yu Gothic UI), so check line breaks on a real PC too.
