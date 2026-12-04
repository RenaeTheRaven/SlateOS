/*
 * slate-web -- Slate OS's web app shell: one site, full screen, nowhere else.
 *
 *   slate-web APP.conf
 *
 * APP.conf (a web app's package; an administrator's copy in
 * /etc/slate/web/ID.conf wins, and only root can write there):
 *
 *   name=YouTube Kids
 *   url=https://www.youtubekids.com/
 *   allow=youtubekids.com accounts.google.com ...   hosts and their subdomains
 *   agent=mobile          optional: say "a phone" (Android, WebKit), so a site
 *                         sends its mobile layout -- far less script and DOM
 *                         than the desktop one, which on YouTube's watch page
 *                         outgrew the iPad's RAM
 *
 * WebKitGTK 4.1, one view, no address bar, no menus, no new windows, no
 * downloads, no camera / microphone / location / notifications.  The
 * on-screen keyboard (svkbd) comes up while a text field has the focus.
 *   - Every navigation -- the page and every frame -- must be https:// to an
 *     allowed host, or it does not happen.
 *   - A link that would open a window opens nowhere unless it is allowed,
 *     and then in place.
 *   - Certificates are checked as WebKit always does; a TLS error ends the
 *     load.  Nothing here turns that off.
 *   - Cookies and storage are kept in $SLATE_DATA, so a sign-in (Google's
 *     own, with its parental controls) persists like the app's other data.
 *   - Media: every frame is told what the iPad 2 can play, before its own
 *     scripts run (media_js): H.264, up to 854x480 at 30 frames a second,
 *     in software.  MediaSource.isTypeSupported, canPlayType and
 *     mediaCapabilities say no to VP8, VP9, AV1, HEVC and anything bigger,
 *     so a site's player (YouTube's) sends streams it can decode in real time
 *     rather than ones it would drop.  GStreamer has no decoder for those
 *     codecs anyway (ui/apps/web/ffmpeg-min.sh).
 *   - Memory: WebKit's pressure limits are set for the iPad's 512 MB, so its
 *     caches are dropped before the kernel has to kill anything (and not
 *     long before: relief costs the page its frame rate).
 * It runs as the user slate, as every Slate OS app does.
 */
#include <gtk/gtk.h>
#include <webkit2/webkit2.h>

#include <signal.h>
#include <stdio.h>
#include <sys/wait.h>
#include <stdlib.h>
#include <string.h>

static char name[128] = "Web app", start[1024] = "", allow[64][128];
static gboolean mobile;          /* agent=mobile: the site's phone layout, the lightest */
static int nallow;

static void load_conf(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) { fprintf(stderr, "slate-web: no %s\n", path); exit(2); }
    char line[2048];
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "name=", 5)) snprintf(name, sizeof(name), "%s", line + 5);
        else if (!strncmp(line, "url=", 4)) snprintf(start, sizeof(start), "%s", line + 4);
        else if (!strcmp(line, "agent=mobile")) mobile = TRUE;
        else if (!strncmp(line, "allow=", 6)) {
            nallow = 0;
            for (char *s = strtok(line + 6, " ,"); s && nallow < 64; s = strtok(NULL, " ,"))
                snprintf(allow[nallow++], sizeof(allow[0]), "%s", s);
        }
    }
    fclose(f);
    if (strncmp(start, "https://", 8)) { fprintf(stderr, "slate-web: url= must be https://\n"); exit(2); }
}

/* https:// to an allowed host (the host itself, or a subdomain of it) */
static gboolean allowed(const char *uri)
{
    if (!uri) return FALSE;
    if (!strcmp(uri, "about:blank")) return TRUE;
    GUri *u = g_uri_parse(uri, G_URI_FLAGS_NONE, NULL);
    if (!u) return FALSE;
    gboolean ok = FALSE;
    const char *host = g_uri_get_host(u);
    if (!g_strcmp0(g_uri_get_scheme(u), "https") && host) {
        size_t hl = strlen(host);
        for (int i = 0; i < nallow && !ok; i++) {
            size_t al = strlen(allow[i]);
            ok = !g_ascii_strcasecmp(host, allow[i]) ||
                 (hl > al && host[hl - al - 1] == '.' && !g_ascii_strcasecmp(host + hl - al, allow[i]));
        }
    }
    g_uri_unref(u);
    return ok;
}

static gboolean on_policy(WebKitWebView *v, WebKitPolicyDecision *d, WebKitPolicyDecisionType t, gpointer x)
{
    if (t == WEBKIT_POLICY_DECISION_TYPE_RESPONSE) {
        /* nothing is downloaded: what WebKit cannot show is refused */
        WebKitResponsePolicyDecision *r = WEBKIT_RESPONSE_POLICY_DECISION(d);
        if (!webkit_response_policy_decision_is_mime_type_supported(r)) { webkit_policy_decision_ignore(d); return TRUE; }
        return FALSE;
    }
    WebKitNavigationAction *a = webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(d));
    const char *uri = webkit_uri_request_get_uri(webkit_navigation_action_get_request(a));
    if (!allowed(uri)) {
        fprintf(stderr, "slate-web: refused %s\n", uri);
        webkit_policy_decision_ignore(d);
        return TRUE;
    }
    if (t == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
        /* no second window: an allowed one opens here */
        webkit_web_view_load_uri(v, uri);
        webkit_policy_decision_ignore(d);
        return TRUE;
    }
    return FALSE;
}

static gboolean no_menu(WebKitWebView *v, WebKitContextMenu *m, GdkEvent *e, WebKitHitTestResult *h, gpointer x) { return TRUE; }
static gboolean deny(WebKitWebView *v, WebKitPermissionRequest *r, gpointer x) { webkit_permission_request_deny(r); return TRUE; }
static void no_download(WebKitWebContext *c, WebKitDownload *d, gpointer x) { webkit_download_cancel(d); }

static gboolean tls_error(WebKitWebView *v, char *uri, GTlsCertificate *c, GTlsCertificateFlags e, gpointer x)
{
    fprintf(stderr, "slate-web: certificate refused for %s (flags 0x%x)\n", uri, (unsigned)e);
    char *html = g_strdup_printf("<body style='background:#000;color:#f4f1ff;font:20px sans-serif;padding:40px'>"
                                 "<h2>%s cannot open this page safely</h2><p>Its certificate could not be verified.</p></body>", name);
    webkit_web_view_load_alternate_html(v, html, uri, NULL);
    g_free(html);
    return TRUE;    /* handled: the page is not loaded */
}

/* SLATE_WEB_STATS=1: the page's video every 5 s (size, time, frames
 * decoded and dropped), for measuring playback on the iPad */
static void stats_done(GObject *o, GAsyncResult *r, gpointer x)
{
    JSCValue *v = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(o), r, NULL);
    if (!v) return;
    char *s = jsc_value_to_string(v);
    fprintf(stderr, "slate-web: video %s\n", s);
    g_free(s);
    g_object_unref(v);
}

static gboolean stats(gpointer x)
{
    static const char js[] =
        "(()=>{const C=t=>window.MediaSource&&MediaSource.isTypeSupported(t)?1:0;"
        "const caps=' [mse avc480='+C('video/mp4; codecs=\"avc1.4d401e\"; width=854; height=480')+"
        "' avc720='+C('video/mp4; codecs=\"avc1.4d401f\"; width=1280; height=720')+"
        "' vp9='+C('video/webm; codecs=\"vp9\"')+' av1='+C('video/mp4; codecs=\"av01.0.05M.08\"')+"
        "' aac='+C('audio/mp4; codecs=\"mp4a.40.2\"')+' opus='+C('audio/webm; codecs=\"opus\"')+']';"
        "const v=document.querySelector('video');"
        "if(window.__slatePlay&&(!v||(v.paused&&v.currentTime==0))){"   /* a test's tap on play */
        "const b=document.querySelector('.ytp-large-play-button,.ytmCuedOverlayPlayButton,button[aria-label=\"Play\"],.player-controls-middle button,#player');"
        "if(b)b.click();if(v)v.play()}"
        "if(!v)return 'none'+caps;"
        "const q=v.getVideoPlaybackQuality?v.getVideoPlaybackQuality():{totalVideoFrames:-1,droppedVideoFrames:-1};"
        "return v.videoWidth+'x'+v.videoHeight+' t='+v.currentTime.toFixed(1)+' paused='+v.paused+"
        "' frames='+q.totalVideoFrames+' dropped='+q.droppedVideoFrames+caps})()";
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(x), js, -1, NULL, NULL, NULL, stats_done, NULL);
    return G_SOURCE_CONTINUE;
}

/* the on-screen keyboard (svkbd) while a text field has the focus: the
 * page tells us (a user script); it lies over the bottom of the page */
static GtkWidget *win;
static GPid kbd;
static int scr_w = 1024, scr_h = 768;
#define KBD_H 270

static void keyboard(gboolean show)
{
    if (show && !kbd) {
        char geo[64];
        snprintf(geo, sizeof(geo), "%dx%d+0+%d", scr_w, KBD_H, scr_h - KBD_H);
        char *argv[] = {"svkbd-mobile-intl", "-g", geo, "-fn", "DejaVu Sans:size=18", NULL};
        g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD, NULL, NULL, &kbd, NULL);
    } else if (!show && kbd) {
        kill(kbd, SIGTERM);
        g_spawn_close_pid(kbd);
        waitpid(kbd, NULL, 0);
        kbd = 0;
    }
}

/* down only if no field took the focus again within half a second */
static guint hide_timer;
static gboolean hide_later(gpointer x) { hide_timer = 0; keyboard(FALSE); return G_SOURCE_REMOVE; }

static void on_kbd(WebKitUserContentManager *m, WebKitJavascriptResult *r, gpointer x)
{
    JSCValue *v = webkit_javascript_result_get_js_value(r);
    gboolean up = jsc_value_to_boolean(v);
    fprintf(stderr, "slate-web: keyboard %s\n", up ? "up" : "down");
    if (hide_timer) { g_source_remove(hide_timer); hide_timer = 0; }
    if (up) keyboard(TRUE);
    else hide_timer = g_timeout_add(500, hide_later, NULL);
}

/* what the iPad 2 decodes (see the top): told to every frame first */
#define MEDIA_W 854
#define MEDIA_H 480
#define MEDIA_FPS 30
#define STR_(x) #x
#define STR(x) STR_(x)
static const char media_js[] =
    "(()=>{const W=" STR(MEDIA_W) ",H=" STR(MEDIA_H) ",F=" STR(MEDIA_FPS) ";"
    "const big=(w,h,f)=>Math.max(w,h)>W||w*h>W*H||f>F;"
    "const no=t=>{if(typeof t!=='string')return false;const s=t.toLowerCase();"
    "if(/vp0?8|vp0?9|av01|av1|hev1|hvc1|dvh1|dvhe|theora/.test(s))return true;"
    "const n=k=>{const m=s.match(new RegExp(k+'\\s*=\\s*\"?([0-9.]+)'));return m?+m[1]:0};"
    "return big(n('width'),n('height'),n('framerate'))};"
    "for(const C of [window.MediaSource,window.ManagedMediaSource,window.WebKitMediaSource])"
    "if(C&&C.isTypeSupported){const o=C.isTypeSupported.bind(C);C.isTypeSupported=t=>!no(t)&&o(t)}"
    "const cp=HTMLMediaElement.prototype.canPlayType;"
    "HTMLMediaElement.prototype.canPlayType=function(t){return no(t)?'':cp.call(this,t)};"
    "const mc=navigator.mediaCapabilities;if(mc&&mc.decodingInfo){const d=mc.decodingInfo.bind(mc);"
    "mc.decodingInfo=c=>{const v=c&&c.video;if(v&&(no(v.contentType)||big(v.width||0,v.height||0,v.framerate||0)))"
    "return Promise.resolve({supported:false,smooth:false,powerEfficient:false});return d(c)}}})()";

static const char kbd_js[] =
    "(()=>{const ed=t=>t&&(t.isContentEditable||(t.tagName==='TEXTAREA')||(t.tagName==='INPUT'&&"
    "!['button','checkbox','radio','submit','reset','range','color','file','image','hidden'].includes(t.type)));"
    "const say=b=>{try{window.webkit.messageHandlers.slateKbd.postMessage(b)}catch(e){}};"
    "const tgt=e=>e.composedPath?e.composedPath()[0]:e.target;"   /* inside shadow DOM too */
    "document.addEventListener('focusin',e=>{if(ed(tgt(e)))say(true)},true);"
    "document.addEventListener('focusout',e=>{if(ed(tgt(e)))say(false)},true);})()";

static void on_title(WebKitWebView *v, GParamSpec *p, gpointer x)
{
    fprintf(stderr, "slate-web: %s\n", webkit_web_view_get_uri(v));
}

int main(int argc, char **argv)
{
    if (argc != 2) { fprintf(stderr, "usage: slate-web APP.conf\n"); return 2; }
    load_conf(argv[1]);
    /* JavaScriptCore sizes its heap from the RAM it sees (512 MB); told less,
     * it collects sooner.  WebKit's processes inherit this. */
    setenv("JSC_forceRAMSize", "201326592", 0);   /* 192 MB */
    gtk_init(&argc, &argv);

    const char *data = getenv("SLATE_DATA");
    char *dd = g_build_filename(data ? data : g_get_user_data_dir(), "web", NULL);
    char *cd = g_build_filename(g_get_tmp_dir(), "slate-web-cache", NULL);
    WebKitWebsiteDataManager *dm = webkit_website_data_manager_new("base-data-directory", dd, "base-cache-directory", cd, NULL);
    /* WebKit's own memory limits, near where the kernel would step in: the
     * web process has about 260 MB before the OOM killer (512 MB, Slate OS
     * and the runtime image beside it).  Relief -- dropping caches, a full
     * garbage collection, on the thread that also draws the video -- starts
     * at 240 MB and gets strict at 270.  Lower, it ran every poll on
     * YouTube's 200 MB page and played it frame by frame. */
    WebKitMemoryPressureSettings *mp = webkit_memory_pressure_settings_new();
    webkit_memory_pressure_settings_set_memory_limit(mp, 300);
    webkit_memory_pressure_settings_set_conservative_threshold(mp, 0.8);
    webkit_memory_pressure_settings_set_strict_threshold(mp, 0.9);
    webkit_memory_pressure_settings_set_poll_interval(mp, 5.0);
    webkit_website_data_manager_set_memory_pressure_settings(mp);   /* the network process */
    WebKitWebContext *ctx = WEBKIT_WEB_CONTEXT(g_object_new(WEBKIT_TYPE_WEB_CONTEXT, "website-data-manager", dm,
                                                            "memory-pressure-settings", mp, NULL));
    webkit_memory_pressure_settings_free(mp);
    webkit_web_context_set_cache_model(ctx, WEBKIT_CACHE_MODEL_DOCUMENT_VIEWER);   /* the least memory */
    webkit_cookie_manager_set_persistent_storage(webkit_web_context_get_cookie_manager(ctx),
                                                 g_build_filename(dd, "cookies.sqlite", NULL),
                                                 WEBKIT_COOKIE_PERSISTENT_STORAGE_SQLITE);
    webkit_cookie_manager_set_accept_policy(webkit_web_context_get_cookie_manager(ctx), WEBKIT_COOKIE_POLICY_ACCEPT_NO_THIRD_PARTY);
    g_signal_connect(ctx, "download-started", G_CALLBACK(no_download), NULL);

    WebKitSettings *s = webkit_settings_new();
    webkit_settings_set_enable_developer_extras(s, FALSE);
    webkit_settings_set_javascript_can_open_windows_automatically(s, FALSE);
    webkit_settings_set_enable_mediasource(s, TRUE);
    webkit_settings_set_media_playback_requires_user_gesture(s, FALSE);
    webkit_settings_set_enable_webgl(s, FALSE);
    webkit_settings_set_enable_smooth_scrolling(s, FALSE);
    webkit_settings_set_hardware_acceleration_policy(s, WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER);   /* no GL here */
    webkit_settings_set_enable_back_forward_navigation_gestures(s, TRUE);
    webkit_settings_set_enable_page_cache(s, FALSE);   /* no pages kept alive for Back */
    if (mobile)
        webkit_settings_set_user_agent(s, "Mozilla/5.0 (Linux; Android 10; Slate OS) AppleWebKit/605.1.15 "
                                          "(KHTML, like Gecko) Version/18.0 Mobile Safari/605.1.15");

    WebKitUserContentManager *ucm = webkit_user_content_manager_new();
    webkit_user_content_manager_add_script(ucm, webkit_user_script_new(media_js, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
                                                                       WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, NULL, NULL));
    webkit_user_content_manager_add_script(ucm, webkit_user_script_new(kbd_js, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
                                                                       WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, NULL, NULL));
    g_signal_connect(ucm, "script-message-received::slateKbd", G_CALLBACK(on_kbd), NULL);
    webkit_user_content_manager_register_script_message_handler(ucm, "slateKbd");
    WebKitWebView *v = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, "web-context", ctx, "settings", s,
                                                    "user-content-manager", ucm, NULL));
    g_signal_connect(v, "decide-policy", G_CALLBACK(on_policy), NULL);
    g_signal_connect(v, "context-menu", G_CALLBACK(no_menu), NULL);
    g_signal_connect(v, "permission-request", G_CALLBACK(deny), NULL);
    g_signal_connect(v, "load-failed-with-tls-errors", G_CALLBACK(tls_error), NULL);
    g_signal_connect(v, "notify::uri", G_CALLBACK(on_title), NULL);

    GtkWidget *w = win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(w), name);
    gtk_window_set_decorated(GTK_WINDOW(w), FALSE);
    gtk_window_fullscreen(GTK_WINDOW(w));
    /* no window manager to honour fullscreen: the whole screen, from 0,0 */
    GdkRectangle g;
    gdk_monitor_get_geometry(gdk_display_get_primary_monitor(gdk_display_get_default()), &g);
    scr_w = g.width;
    scr_h = g.height;
    gtk_window_set_default_size(GTK_WINDOW(w), g.width, g.height);
    gtk_window_move(GTK_WINDOW(w), 0, 0);
    gtk_container_add(GTK_CONTAINER(w), GTK_WIDGET(v));
    g_signal_connect(w, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    gtk_widget_show_all(w);
    /* tests (slate-web-session passes these only when root asked, through
     * /run/slate-web.test): another start page -- still an allowed one --
     * and playback started without a tap, which a script cannot give */
    const char *t = getenv("SLATE_WEB_START");
    if (t && allowed(t)) snprintf(start, sizeof(start), "%s", t);
    if (getenv("SLATE_WEB_PLAY"))
        webkit_user_content_manager_add_script(ucm, webkit_user_script_new("window.__slatePlay=1", WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                                                           WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, NULL, NULL));
    webkit_web_view_load_uri(v, start);
    if (getenv("SLATE_WEB_STATS")) g_timeout_add_seconds(5, stats, v);
    gtk_main();
    keyboard(FALSE);
    return 0;
}
