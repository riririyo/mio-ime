# Pictures of mio's windows without Windows

Not part of the product build. Everything shown is made up (`main.cc`).

    apt-get install qt6-base-dev libabsl-dev fonts-noto-cjk imagemagick
    cd tools/mio_preview
    ./build.sh ../../src ./preview      # はじめに, 月末まとめ, モジレコ with stand-ins (stub/) for the converter
    ./preview OUT welcome [dark]        # also: recap empty off history long many image toast
    ./preview OUT frames                # はじめに every 40 ms, to look for flicker
    ./preview OUT show-recap [dark]     # stays open (show-welcome, show-history, show-long): use it by hand or under Xvfb

The real settings window (real `config_dialog.cc` and `config.proto`, only the connection is a stand-in):

    apt-get install protobuf-compiler libprotobuf-dev qt6-tools-dev-tools
    settings/build.sh ./settings_preview
    ./settings_preview OUT [dark] [WxH]  # settings-NN: every page; full-NN: long pages whole
    ./settings_preview --show [dark]     # MIO_PAGE=5 opens page 5, MIO_PASTE=1 the window for pasting, MIO_SWITCH=1 changes the theme
    ./settings_preview --save            # turns every switch once and prints the setting that was saved

    ./check_qt.sh                        # do the windows use a part of Qt that mio is shipped without? (needs clang)

`QT_QPA_PLATFORM=offscreen` for pictures without a screen, `QT_SCALE_FACTOR=1.5` for a high-density one,
`MIO_T=<ms>` holds the moving pictures of the tour at one moment. Fonts differ from Windows (Noto instead of
Segoe UI / Yu Gothic UI), so check line breaks on a real PC too.
