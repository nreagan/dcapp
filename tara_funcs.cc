#include <string>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <sys/resource.h>
#include "TaraDraw/TaraDraw.hh"
#include "PixelStream/curlLib.hh"
#include "app_data.hh"

extern appdata AppData;

extern void Idle(void);
extern void Terminate(int);
extern void UpdateDisplay(void);

// bench: BENCH_FRAMES=N makes dcapp redraw on every pass with no refresh throttle, record N
// frame-to-frame times, write them to BENCH_OUT and exit. The csv has the columns of the
// dcapp-pl harness; begin and end are not measured here and stay 0. A "# key=value" line above
// the header holds the load time (entry to main until the first pass of the run loop) and the
// peak resident memory; there is no graphics memory counter here.
bool bench_enabled = getenv("BENCH_FRAMES") && atoi(getenv("BENCH_FRAMES")) > 0;
double bench_load_start = 0; // set on entry to main, in ms
static double bench_load_ms = -1;

static void bench_frame(void)
{
    static double *samples = 0x0;
    static double last = 0;
    static int count = -1, frames = 0;
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    double now = ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;

    // the first frame only starts the clock
    if (count < 0)
    {
        frames = atoi(getenv("BENCH_FRAMES"));
        samples = (double *)calloc(frames, sizeof(double));
    }
    else samples[count] = now - last;
    last = now;
    if (++count < frames) return;

    const char *path = getenv("BENCH_OUT") ? getenv("BENCH_OUT") : "bench.csv";
    FILE *file = fopen(path, "w");
    if (file)
    {
        // peak resident memory: kilobytes on linux, bytes on macos
        struct rusage usage;
        double peak_ram_mb = 0;
        if (getrusage(RUSAGE_SELF, &usage) == 0)
        {
#ifdef __APPLE__
            peak_ram_mb = usage.ru_maxrss / (1024.0 * 1024.0);
#else
            peak_ram_mb = usage.ru_maxrss / 1024.0;
#endif
        }
        fprintf(file, "# load_ms=%.1f peak_ram_mb=%.1f\n", bench_load_ms, peak_ram_mb);
        fprintf(file, "frame,total_ms,begin_ms,end_ms\n");
        for (int i = 0; i < frames; i++) fprintf(file, "%d,%.6f,0.000000,0.000000\n", i, samples[i]);
        fclose(file);
    }
    else fprintf(stderr, "Could not write bench output '%s'\n", path);
    Terminate(0);
}

extern void HandleMouseMotion(double, double);
extern void HandleMousePress(double, double);
extern void HandleMouseRelease(void);
extern void HandleKeyboard(unsigned char);

static void app_run(void);
static void app_term(void);
void mouse_click(ButtonEvent);
void key_click(KeyboardEvent);
void win_config(ConfigureEvent);
void win_close(WinCloseEvent);
void SwapBuffers(void);

static struct
{
    tdWindow id;
    tdGLContext *gl_context;
    double width;
    double height;
} mywin;


void ui_init(const std::string &xdisplay)
{
    tdInitialize(xdisplay);
}


void window_init(const std::string &displayId, bool fullscreen, int winOriginX, int winOriginY, int winSizeX, int winSizeY)
{
    tdRegion usable;
    tdGetScreenData(0x0, &usable);
    
    std::string d = "dcapp";
    if (!displayId.empty()) d = displayId;

    if (fullscreen)
    {
        mywin.id = tdOpenFullScreen(d);
        mywin.width = usable.width;
        mywin.height = usable.height;
    }
    else
    {
        mywin.id = tdOpenWindow(d, (float)winOriginX, usable.top - (float)winOriginY, (float)winSizeX, (float)winSizeY, tdAlignLeft | tdAlignTop);
        mywin.width = (double)winSizeX;
        mywin.height = (double)winSizeY;
    }

    mywin.gl_context = tdGLCreateContext(mywin.id);
}


void mouse_click(ButtonEvent btn)
{
    if (btn.state == tdPressed) HandleMousePress(btn.pos.x/mywin.width, btn.pos.y/mywin.height);
    else HandleMouseRelease();
}


void key_click(KeyboardEvent kbd)
{
    if (kbd.state == tdPressed && kbd.key) // Ignore if "specialkey" pressed
    {
        // Pressing 0x1b (escape) toggles fullscreen mode
        if (kbd.key == 0x1b) tdToggleFullScreen();
        // Change 0x7f (delete) to 0x08 (backspace) for standardization
        else if (kbd.key == 0x7f) HandleKeyboard(0x08);
        else HandleKeyboard(kbd.key);
    }
}


void win_config(ConfigureEvent cfg)
{
    AppData.toplevel->reshape(cfg.size.width, cfg.size.height);
    mywin.width = cfg.size.width;
    mywin.height = cfg.size.height;
    tdGLSetContext(mywin.gl_context);
    tdGLReshapeContext(0, 0, 0, cfg.size.width, cfg.size.height);
}


void win_close(WinCloseEvent /* wcl */)
{
    app_term();
}


static void app_run(void)
{
    static unsigned passnum = 0;
    tdPosition pos;
    std::list<PixelStreamItem *>::iterator psitem;

    // bench: the first pass ends the load time
    if (bench_enabled && bench_load_ms < 0)
    {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        bench_load_ms = ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6 - bench_load_start;
    }

    passnum++;
    Idle();
    tdGetPointer(nullptr, &pos);
    HandleMouseMotion(pos.x/mywin.width, pos.y/mywin.height);
    tdProcessEvents(mouse_click, key_click, win_config, win_close);

    for (psitem = AppData.pixelstreams.begin(); psitem != AppData.pixelstreams.end(); psitem++)
        (*psitem)->psd->updateStatus();
    curlLibRun();
    AppData.toplevel->updateStreams(passnum);

    // bench: run logic and redraw on every pass, as dcapp-pl does
    if (bench_enabled) UpdateDisplay();

    if (tdNeedsRedraw(mywin.id))
    {
        AppData.toplevel->draw();
        SwapBuffers();
        AppData.last_update->restart();
        if (bench_enabled) bench_frame();
    }
}


static void app_term(void)
{
    Terminate(0);
}


void ui_terminate(void)
{
    tdTerminate();
}


void mainloop(void)
{
    tdMainLoop(app_run, app_term);
}


void SetNeedsRedraw(void)
{
    tdSetNeedsRedraw(mywin.id);
}


void SwapBuffers(void)
{
    tdGLSwapBuffers();
}


void UpdateDisplay(void)
{
    AppData.toplevel->setCurrentPanel();
    AppData.DisplayLogic();
    SetNeedsRedraw();
}
