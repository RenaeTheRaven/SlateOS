/* SlateLauncher.m -- the Slate OS launcher for iOS: one black screen.
 *
 * The app itself starts nothing.  It runs as the ordinary user, writes a
 * request into /var/mobile/Library/Slate and shows what the root helper
 * (slate-launch2, started by launchd) answers.  The rules are the helper's;
 * this file only asks, shows and cancels.  See README.md.
 *
 *   launch2-request   "check ID" or "launch ID"            (app -> helper)
 *   launch2-alive     the time, rewritten every second while a start is
 *                     pending: the helper stops when it goes stale
 *   launch2-cancel    "ID reason": the pending start ID is withdrawn
 *   launch2-status    key=value lines                      (helper -> app)
 *
 * Leaving the app (Home, lock) while a start is pending withdraws it: nothing
 * happens behind the owner's back.
 */
#include "mini-uikit.h"

#define DIR "/var/mobile/Library/Slate/"
#define VERSION "Alpha 0.2"
#define LAUNCHER "Launcher 2.0"
#define BATTERY_MIN 10          /* percent: below this, and not charging, no start */

enum { ST_CHECKING, ST_IDLE, ST_PENDING, ST_HANDOVER, ST_ENDED };

struct status {
    long id, waited, patience, load10, installed, loader_used, off, calm10;
    char state[24], detail[400], kernel[64];
};

static void put(const char *name, const char *text) {
    char p[160];
    snprintf(p, sizeof p, DIR "%s", name);
    FILE *f = fopen(p, "w");
    if (!f) return;
    fprintf(f, "%s\n", text);
    fclose(f);
}

/* The same, but the file is never seen empty or half written: the helper
 * reads launch2-alive every second, and on 2026-12-06 it once found it
 * between this program's truncating and writing it, and took the app for
 * gone. */
static void put_whole(const char *name, const char *text) {
    char p[160], t[168];
    snprintf(p, sizeof p, DIR "%s", name);
    snprintf(t, sizeof t, DIR "%s.tmp", name);
    FILE *f = fopen(t, "w");
    if (!f) return;
    fprintf(f, "%s\n", text);
    fclose(f);
    rename(t, p);
}

static int read_status(struct status *s) {
    char line[480];
    memset(s, 0, sizeof *s);
    FILE *f = fopen(DIR "launch2-status", "r");
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) {
        unsigned long n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        char *v = line;
        while (*v && *v != '=') v++;
        if (!*v) continue;
        *v++ = 0;
        if (!strcmp(line, "id")) s->id = strtol(v, NULL, 10);
        else if (!strcmp(line, "waited")) s->waited = strtol(v, NULL, 10);
        else if (!strcmp(line, "patience")) s->patience = strtol(v, NULL, 10);
        else if (!strcmp(line, "load10")) s->load10 = strtol(v, NULL, 10);
        else if (!strcmp(line, "calm10")) s->calm10 = strtol(v, NULL, 10);
        else if (!strcmp(line, "installed")) s->installed = strtol(v, NULL, 10);
        else if (!strcmp(line, "loader_used")) s->loader_used = strtol(v, NULL, 10);
        else if (!strcmp(line, "off")) s->off = strtol(v, NULL, 10);
        else if (!strcmp(line, "state")) strncpy(s->state, v, sizeof s->state - 1);
        else if (!strcmp(line, "detail")) strncpy(s->detail, v, sizeof s->detail - 1);
        else if (!strcmp(line, "kernel")) strncpy(s->kernel, v, sizeof s->kernel - 1);
    }
    fclose(f);
    return 1;
}

static NSString *S(const char *c) { return [NSString stringWithUTF8String:c]; }
static UIColor *grey(void) { return [UIColor colorWithWhite:0.62f alpha:1]; }
static UIColor *green(void) { return [UIColor colorWithRed:0.30f green:0.85f blue:0.45f alpha:1]; }
static UIColor *amber(void) { return [UIColor colorWithRed:1.0f green:0.75f blue:0.20f alpha:1]; }
static UIColor *red(void) { return [UIColor colorWithRed:1.0f green:0.36f blue:0.30f alpha:1]; }

#define ROWS 4
@interface Main : UIViewController {
    UILabel *title, *edition, *version, *statusTitle, *statusDetail, *footer;
    UIView *rule, *dot[ROWS];
    UILabel *rowName[ROWS], *rowValue[ROWS];
    UIButton *launch, *cancel;
    UIProgressView *bar;
    int state, snaps, ticks;
    long reqid, askedAt, lastCheck;
    BOOL ready, batteryOK;
}
- (void)leftApp;
- (void)cameBack;
- (void)check;
- (void)battery;
- (void)buttons;
- (void)snapshot;
- (void)ask:(const char *)what;
- (void)withdraw:(const char *)why;
- (void)show:(const char *)t detail:(const char *)d;
- (void)row:(int)i value:(const char *)v color:(UIColor *)c;
- (void)readiness:(struct status *)s;
@end

@implementation Main

- (UILabel *)label:(CGFloat)size color:(UIColor *)c align:(NSInteger)a {
    UILabel *l = [[UILabel alloc] initWithFrame:R(0, 0, 10, 10)];
    [l setBackgroundColor:[UIColor clearColor]];
    [l setTextColor:c];
    [l setFont:[UIFont systemFontOfSize:size]];
    [l setTextAlignment:a];
    [[self view] addSubview:l];
    return l;
}

- (UIButton *)button:(const char *)text action:(SEL)a {
    UIButton *b = [UIButton buttonWithType:0];
    [b setTitle:S(text) forState:0];
    [b setTitleColor:[UIColor whiteColor] forState:0];
    [b setTitleColor:[UIColor colorWithWhite:0.35f alpha:1] forState:2];      /* disabled */
    [b setTitleColor:[UIColor colorWithWhite:0.6f alpha:1] forState:1];       /* held down */
    [[b layer] setBorderWidth:1];
    [[b layer] setCornerRadius:10];
    [[b layer] setBorderColor:[[UIColor whiteColor] CGColor]];
    [b addTarget:self action:a forControlEvents:1 << 6];                        /* touch up inside */
    [[self view] addSubview:b];
    return b;
}

- (void)viewDidLoad {
    static const char *names[ROWS] = { "Slate OS on this iPad", "This iOS session", "iOS activity", "Battery" };
    int i;
    [[self view] setBackgroundColor:[UIColor blackColor]];
    title = [self label:54 color:[UIColor whiteColor] align:1];
    UIFont *thin = [UIFont fontWithName:S("HelveticaNeue-UltraLight") size:58];
    if (thin) [title setFont:thin];
    [title setText:S("Slate OS")];
    edition = [self label:16 color:grey() align:1];
    [edition setText:S("Android Experimental Edition")];
    version = [self label:13 color:[UIColor colorWithWhite:0.45f alpha:1] align:1];
    [version setText:S(VERSION "  \xc2\xb7  " LAUNCHER)];
    [version setAdjustsFontSizeToFitWidth:YES];
    rule = [[UIView alloc] initWithFrame:R(0, 0, 10, 1)];
    [rule setBackgroundColor:[UIColor colorWithWhite:0.22f alpha:1]];
    [[self view] addSubview:rule];
    for (i = 0; i < ROWS; i++) {
        dot[i] = [[UIView alloc] initWithFrame:R(0, 0, 10, 10)];
        [[dot[i] layer] setCornerRadius:5];
        [dot[i] setBackgroundColor:[UIColor colorWithWhite:0.3f alpha:1]];
        [[self view] addSubview:dot[i]];
        rowName[i] = [self label:16 color:[UIColor whiteColor] align:0];
        [rowName[i] setText:S(names[i])];
        rowValue[i] = [self label:15 color:grey() align:2];
        [rowValue[i] setAdjustsFontSizeToFitWidth:YES];
        [rowValue[i] setText:S("checking")];
    }
    launch = [self button:"Launch Slate OS" action:@selector(tapLaunch)];
    [[launch titleLabel] setFont:[UIFont systemFontOfSize:21]];
    cancel = [self button:"Cancel" action:@selector(tapCancel)];
    [[cancel titleLabel] setFont:[UIFont systemFontOfSize:17]];
    [[cancel layer] setBorderColor:[[UIColor colorWithWhite:0.5f alpha:1] CGColor]];
    statusTitle = [self label:19 color:[UIColor whiteColor] align:1];
    statusDetail = [self label:15 color:grey() align:1];
    [statusDetail setNumberOfLines:5];
    bar = [[UIProgressView alloc] initWithProgressViewStyle:0];
    [bar setProgressTintColor:[UIColor whiteColor]];
    [bar setTrackTintColor:[UIColor colorWithWhite:0.2f alpha:1]];
    [[self view] addSubview:bar];
    footer = [self label:12 color:[UIColor colorWithWhite:0.42f alpha:1] align:1];
    [footer setNumberOfLines:3];
    [footer setText:S("Slate OS starts only when you ask for it here. iOS stays installed: restarting the iPad returns to iOS.")];
    [[UIDevice currentDevice] setBatteryMonitoringEnabled:YES];
    reqid = (long)time(NULL) % 100000000;
    [self check];
    [NSTimer scheduledTimerWithTimeInterval:0.5 target:self selector:@selector(tick) userInfo:nil repeats:YES];
}

- (void)viewDidLayoutSubviews {
    CGRect b = [[self view] bounds];
    CGFloat W = b.size.width, H = b.size.height;
    CGFloat w = W - 48 > 520 ? 520 : W - 48, x = (W - w) / 2;
    BOOL small = H < 700;
    CGFloat y = small ? 18 : (H > 900 ? 90 : 40);
    int i;
    [title setFrame:R(x, y, w, small ? 52 : 70)]; y += small ? 52 : 74;
    [edition setFrame:R(x, y, w, 22)]; y += 24;
    [version setFrame:R(x, y, w, 18)]; y += small ? 26 : 40;
    [rule setFrame:R(x, y, w, 1)]; y += small ? 10 : 22;
    for (i = 0; i < ROWS; i++) {
        CGFloat h = small ? 28 : 38;
        [dot[i] setFrame:R(x, y + h / 2 - 5, 10, 10)];
        [rowName[i] setFrame:R(x + 22, y, w * 0.5f, h)];
        [rowValue[i] setFrame:R(x + 22 + w * 0.5f, y, w - 22 - w * 0.5f, h)];
        y += h;
    }
    y += small ? 10 : 26;
    [launch setFrame:R(x, y, w, small ? 46 : 58)]; y += small ? 54 : 78;
    [statusTitle setFrame:R(x, y, w, 26)]; y += 30;
    [statusDetail setFrame:R(x, y, w, small ? 60 : 96)]; y += small ? 64 : 104;
    [bar setFrame:R(x, y, w, 4)]; y += small ? 14 : 26;
    [cancel setFrame:R(x + w / 4, y, w / 2, small ? 36 : 44)];
    [footer setFrame:R(x, H - (small ? 44 : 64), w, small ? 40 : 48)];
}

- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)shouldAutorotate { return YES; }

/* a picture of the screen for whoever is debugging over the cable */
- (void)snapshot {
    char p[160];
    if (access(DIR "debug-snapshot", 0) != 0) return;
    UIView *v = [self view];
    UIGraphicsBeginImageContextWithOptions([v bounds].size, YES, 1);
    [[v layer] renderInContext:UIGraphicsGetCurrentContext()];
    UIImage *img = UIGraphicsGetImageFromCurrentImageContext();
    UIGraphicsEndImageContext();
    snprintf(p, sizeof p, DIR "snap-%02d.png", snaps++ % 40);
    [UIImagePNGRepresentation(img) writeToFile:S(p) atomically:YES];
}

- (void)row:(int)i value:(const char *)v color:(UIColor *)c {
    [rowValue[i] setText:S(v)];
    [dot[i] setBackgroundColor:c];
}

- (void)show:(const char *)t detail:(const char *)d {
    [statusTitle setText:S(t)];
    [statusDetail setText:S(d)];
}

- (void)buttons {
    BOOL pending = state == ST_PENDING;
    [launch setEnabled:(state == ST_IDLE || state == ST_ENDED) && ready && batteryOK];
    [launch setAlpha:(state == ST_IDLE || state == ST_ENDED) && ready && batteryOK ? 1.0f : 0.45f];
    [cancel setHidden:!pending];
    [bar setHidden:!(pending || state == ST_HANDOVER)];
    [[UIApplication sharedApplication] setIdleTimerDisabled:pending || state == ST_HANDOVER];
}

- (void)ask:(const char *)what {
    char t[64];
    reqid++;
    askedAt = (long)time(NULL);
    snprintf(t, sizeof t, "%s %ld", what, reqid);
    put("launch2-request", t);
}

- (void)withdraw:(const char *)why {
    char t[64];
    snprintf(t, sizeof t, "%ld %s", reqid, why);
    put_whole("launch2-cancel", t);
}

- (void)check {
    state = ST_CHECKING;
    lastCheck = (long)time(NULL);
    [self ask:"check"];
    [self buttons];
}

- (void)battery {
    char t[64];
    float l = [[UIDevice currentDevice] batteryLevel];
    NSInteger st = [[UIDevice currentDevice] batteryState];
    int pct = (int)(l * 100 + 0.5f);
    BOOL charging = st == 2 || st == 3;
    if (l < 0) {
        batteryOK = YES;
        [self row:3 value:"level unknown" color:amber()];
        return;
    }
    batteryOK = pct >= BATTERY_MIN || charging;
    snprintf(t, sizeof t, "%d%%%s", pct, st == 3 ? ", full" : st == 2 ? ", charging" : "");
    if (!batteryOK) snprintf(t, sizeof t, "%d%%: charge first", pct);
    [self row:3 value:t color:!batteryOK ? red() : pct < 20 && !charging ? amber() : green()];
}

- (void)readiness:(struct status *)s {
    char t[96];
    ready = s->installed && !s->loader_used && !s->off;
    if (s->off) [self row:0 value:"switched off from the computer" color:red()];
    else if (s->installed) { snprintf(t, sizeof t, "installed%s%s", s->kernel[0] ? ", kernel of " : "", s->kernel); [self row:0 value:t color:green()]; }
    else [self row:0 value:"not installed" color:red()];
    if (s->loader_used) [self row:1 value:"restart the iPad first" color:red()];
    else [self row:1 value:"ready" color:green()];
    snprintf(t, sizeof t, "%s (load %ld.%ld)", s->load10 < s->calm10 ? "settled" : "busy: a start will wait", s->load10 / 10, s->load10 % 10);
    [self row:2 value:t color:s->load10 < s->calm10 ? green() : amber()];
}

- (void)tick {
    struct status s;
    char t[96], d[400];
    int before = state;
    long now = (long)time(NULL);
    ticks++;
    [self battery];
    if (state == ST_PENDING) { snprintf(t, sizeof t, "%ld", now); put_whole("launch2-alive", t); }
    int have = read_status(&s) && s.id == reqid;
    if (state == ST_CHECKING) {
        if (have && (!strcmp(s.state, "ready") || !strcmp(s.state, "notready"))) {
            [self readiness:&s];
            state = ST_IDLE;
            if (!strcmp(s.state, "ready") && batteryOK) [self show:"Ready" detail:"Tap Launch Slate OS to start Android. You can cancel until the screen goes dark."];
            else if (!batteryOK) [self show:"Battery too low" detail:"Slate OS is not started below 10% unless the iPad is charging. Plug it in, or charge it first."];
            else [self show:"Not ready" detail:s.detail];
        } else if (now - askedAt > 12) {
            [self show:"The launcher's helper does not answer" detail:"Its root helper has to be installed from the computer (ios-standalone.sh launcher2-install). Nothing can be started from here until then."];
            ready = NO;
            if (now - askedAt > 20) [self ask:"check"];
        }
    } else if (state == ST_IDLE || state == ST_ENDED) {
        if (now - lastCheck >= 10) { lastCheck = now; [self ask:"check"]; }
        else if (have && (!strcmp(s.state, "ready") || !strcmp(s.state, "notready"))) {
            [self readiness:&s];
            if (state == ST_IDLE && !strcmp(s.state, "notready")) [self show:"Not ready" detail:s.detail];
        }
    } else if (state == ST_PENDING || state == ST_HANDOVER) {
        if (!have) {
            if (now - askedAt > 15 && state == ST_PENDING) {
                [self withdraw:"no answer"];
                state = ST_ENDED;
                [self show:"The launcher's helper does not answer" detail:"The request was withdrawn. Nothing was started."];
            }
        } else if (!strcmp(s.state, "waiting")) {
            snprintf(t, sizeof t, "Waiting for iOS to settle  \xc2\xb7  %ld s", s.waited);
            snprintf(d, sizeof d, "iOS is busy (load %ld.%ld; a start needs it under %ld.%ld for ten seconds). This can take a few minutes after a restart, %ld s at most. Keep this screen open. Cancel stops it.",
                     s.load10 / 10, s.load10 % 10, s.calm10 / 10, s.calm10 % 10, s.patience);
            [self show:t detail:d];
            [bar setProgress:s.patience ? (float)s.waited / (float)s.patience : 0 animated:YES];
        } else if (!strcmp(s.state, "settling")) {
            snprintf(t, sizeof t, "Preparing to start  \xc2\xb7  %ld s", s.waited);
            [self show:t detail:"iOS is calm. Slate OS starts in a few seconds. Cancel stops it."];
            [bar setProgress:0.9f animated:YES];
        } else if (!strcmp(s.state, "handover")) {
            state = ST_HANDOVER;
            [self show:"Starting Slate OS" detail:"The screen goes dark now. When it is dark, press the Home button once. Android appears about a minute later."];
            [bar setProgress:1.0f animated:YES];
        } else if (!strcmp(s.state, "refused") || !strcmp(s.state, "cancelled")) {
            state = ST_ENDED;
            [self show:!strcmp(s.state, "refused") ? "Not started" : "Cancelled" detail:s.detail];
            lastCheck = 0;
        }
    }
    if (before != state || ticks == 2) { [self buttons]; [self snapshot]; }
    else if (state == ST_PENDING && ticks % 20 == 0) [self snapshot];
}

- (void)tapLaunch {
    char t[32];
    if (!(state == ST_IDLE || state == ST_ENDED) || !ready || !batteryOK) return;
    unlink(DIR "launch2-cancel");
    snprintf(t, sizeof t, "%ld", (long)time(NULL));
    put_whole("launch2-alive", t);
    [self ask:"launch"];
    state = ST_PENDING;
    [bar setProgress:0 animated:NO];
    [self show:"Asking to start" detail:"Checking with the launcher's helper."];
    [self buttons];
    [self snapshot];
}

- (void)tapCancel {
    if (state != ST_PENDING) return;
    [self withdraw:"cancel button"];
    [self show:"Cancelling" detail:"Withdrawing the request."];
}

- (void)leftApp {
    if (state == ST_PENDING) {
        [self withdraw:"left the app"];
        state = ST_ENDED;
        [self show:"Cancelled" detail:"You left the launcher while a start was pending, so the request was withdrawn. Nothing was started."];
        [self buttons];
    }
}

- (void)cameBack {
    if (state != ST_PENDING && state != ST_HANDOVER) { lastCheck = 0; if (state == ST_CHECKING) [self check]; }
}
@end

@interface AppDelegate : UIResponder {
    UIWindow *window;
    Main *ctl;
}
@end

@implementation AppDelegate
- (BOOL)application:(id)app didFinishLaunchingWithOptions:(id)opts {
    window = [[UIWindow alloc] initWithFrame:[[UIScreen mainScreen] bounds]];
    [window setBackgroundColor:[UIColor blackColor]];
    ctl = [[Main alloc] init];
    [window setRootViewController:ctl];
    [window makeKeyAndVisible];
    return YES;
}
- (UIWindow *)window { return window; }
- (void)setWindow:(UIWindow *)w { }
- (void)applicationDidEnterBackground:(id)app { [ctl leftApp]; }
- (void)applicationWillEnterForeground:(id)app { [ctl cameBack]; }
@end

int main(int argc, char **argv) {
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, S("AppDelegate"));
    }
}
