// OpenRadioGram (C++ / Qt 6): start-up, the opening picture, the main window.
#include "app.h"
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QMouseEvent>
#include <QScreen>
#include <QSplashScreen>
#include <QTimer>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

extern const unsigned int SPLASH_PNG_LEN;
extern const unsigned char SPLASH_PNG[];

static constexpr int SPLASH_MS = 5000;   // how long the opening picture shows

// The opening picture (ORGLarge.png, built into the program, else beside it), centred on the
// screen for 5 seconds; a click closes it sooner.
static void show_splash(QWidget *app) {
    QPixmap img;
    if (SPLASH_PNG_LEN) img.loadFromData(SPLASH_PNG, SPLASH_PNG_LEN, "PNG");
    if (img.isNull()) {
        QString path = QDir(program_dir()).filePath("ORGLarge.png");
        if (QFileInfo(path).isFile()) img.load(path);
    }
    if (img.isNull()) return;
    QScreen *scr = app->screen() ? app->screen() : QGuiApplication::primaryScreen();
    int screen_h = scr ? scr->geometry().height() : 900;
    // Shown at the same size as before the built-in picture was stored smaller (900 instead of
    // 1254 pixels): the 1254-pixel size divided by a whole number, within about 60% of the screen height.
    constexpr int SHOWN_FROM = 1254;
    int limit = std::max(200, int(screen_h * 0.6));
    int factor = (SHOWN_FROM + limit - 1) / limit;   // rounded up
    int target = SHOWN_FROM / std::max(1, factor);
    if (std::max(img.width(), img.height()) > target)
        img = img.scaled(target, target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    auto *splash = new QSplashScreen(scr, img, Qt::WindowStaysOnTopHint);   // a click closes it
    splash->setAttribute(Qt::WA_DeleteOnClose);
    if (scr) {
        QRect g = scr->geometry();
        splash->move(g.x() + (g.width() - img.width()) / 2, g.y() + (g.height() - img.height()) / 2);
    }
    splash->show();
    // Keep it in front of the main window (which finishes opening, resizing and taking focus
    // in the first moments) for the whole 5 seconds.
    auto on_top = [splash]() {
        if (!splash->isVisible()) { // clicked: it hid itself, so close it for good
            splash->close();
            return;
        }
        splash->raise();
#ifdef Q_OS_WIN
        SetWindowPos(reinterpret_cast<HWND>(splash->winId()), HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
#endif
    };
    splash->raise();
    auto *keep = new QTimer(splash);
    QObject::connect(keep, &QTimer::timeout, splash, on_top);
    keep->start(150);
    QPointer<QSplashScreen> p = splash;
    QTimer::singleShot(SPLASH_MS, splash, [p]() {
        if (p) p->close();
    });
}

int main(int argc, char *argv[]) {
    QApplication a(argc, argv);
    QApplication::setApplicationName("OpenRadioGram");
    QApplication::setApplicationVersion("1.71.1");
    // the three font families of View > Fonts, on every computer
    QFont::insertSubstitutions("Helvetica", {"Arial", "Liberation Sans", "DejaVu Sans"});
    QFont::insertSubstitutions("Times", {"Times New Roman", "Liberation Serif", "DejaVu Serif"});
    QFont::insertSubstitutions("Courier", {"Courier New", "Liberation Mono", "DejaVu Sans Mono"});
    RadiogramApp *w = nullptr;
    try {
        w = new RadiogramApp;
    } catch (const std::exception &exc) {
        mb::showerror(APP_TITLE, "The data file could not be opened:\n" + QString::fromUtf8(exc.what()));
        return 1;
    }
    w->setAttribute(Qt::WA_DeleteOnClose);
    w->show();
    show_splash(w);
    return a.exec();
}
