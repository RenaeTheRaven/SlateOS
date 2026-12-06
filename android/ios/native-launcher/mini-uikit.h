/* mini-uikit.h -- the handful of declarations the Slate OS launcher uses.
 *
 * Written by hand from Apple's public documentation of these classes and
 * functions.  No Apple SDK is read or shipped: the program is compiled
 * against this file and bound to the iPad's own libraries when it starts.
 * 32-bit iOS only (armv7): CGFloat is float, NSInteger is int.
 */
typedef signed char BOOL;
#define YES ((BOOL)1)
#define NO ((BOOL)0)
#define nil ((id)0)
#define NULL ((void *)0)
typedef int NSInteger;
typedef unsigned int NSUInteger;
typedef float CGFloat;
typedef double NSTimeInterval;
typedef struct { CGFloat x, y; } CGPoint;
typedef struct { CGFloat width, height; } CGSize;
typedef struct { CGPoint origin; CGSize size; } CGRect;
typedef struct CGColor *CGColorRef;
typedef struct CGContext *CGContextRef;
static inline CGRect R(CGFloat x, CGFloat y, CGFloat w, CGFloat h) { CGRect r; r.origin.x = x; r.origin.y = y; r.size.width = w; r.size.height = h; return r; }

__attribute__((objc_root_class))
@interface NSObject { Class isa; }
+ (id)alloc;
- (id)init;
- (void)release;
@end
@interface NSString : NSObject
+ (id)stringWithUTF8String:(const char *)s;
- (const char *)UTF8String;
@end
@interface NSData : NSObject
- (BOOL)writeToFile:(NSString *)path atomically:(BOOL)a;
@end
@interface NSTimer : NSObject
+ (NSTimer *)scheduledTimerWithTimeInterval:(NSTimeInterval)t target:(id)target selector:(SEL)s userInfo:(id)u repeats:(BOOL)r;
@end

@interface CALayer : NSObject
- (void)setBorderColor:(CGColorRef)c;
- (void)setBorderWidth:(CGFloat)w;
- (void)setCornerRadius:(CGFloat)r;
- (void)renderInContext:(CGContextRef)c;
@end
@interface UIColor : NSObject
+ (UIColor *)blackColor;
+ (UIColor *)whiteColor;
+ (UIColor *)clearColor;
+ (UIColor *)colorWithWhite:(CGFloat)w alpha:(CGFloat)a;
+ (UIColor *)colorWithRed:(CGFloat)r green:(CGFloat)g blue:(CGFloat)b alpha:(CGFloat)a;
- (CGColorRef)CGColor;
@end
@interface UIFont : NSObject
+ (UIFont *)systemFontOfSize:(CGFloat)s;
+ (UIFont *)boldSystemFontOfSize:(CGFloat)s;
+ (UIFont *)fontWithName:(NSString *)n size:(CGFloat)s;
@end
@interface UIImage : NSObject
@end
@interface UIResponder : NSObject
@end
@interface UIView : UIResponder
- (id)initWithFrame:(CGRect)f;
- (void)addSubview:(UIView *)v;
- (void)setFrame:(CGRect)f;
- (CGRect)bounds;
- (void)setBackgroundColor:(UIColor *)c;
- (void)setHidden:(BOOL)h;
- (void)setAlpha:(CGFloat)a;
- (CALayer *)layer;
@end
@interface UIWindow : UIView
- (void)setRootViewController:(id)c;
- (void)makeKeyAndVisible;
@end
@interface UILabel : UIView
- (void)setText:(NSString *)t;
- (void)setTextColor:(UIColor *)c;
- (void)setFont:(UIFont *)f;
- (void)setTextAlignment:(NSInteger)a;
- (void)setNumberOfLines:(NSInteger)n;
- (void)setAdjustsFontSizeToFitWidth:(BOOL)b;
@end
@interface UIControl : UIView
- (void)addTarget:(id)t action:(SEL)a forControlEvents:(NSUInteger)e;
- (void)setEnabled:(BOOL)e;
@end
@interface UIButton : UIControl
+ (id)buttonWithType:(NSInteger)t;
- (void)setTitle:(NSString *)t forState:(NSUInteger)s;
- (void)setTitleColor:(UIColor *)c forState:(NSUInteger)s;
- (UILabel *)titleLabel;
@end
@interface UIProgressView : UIView
- (id)initWithProgressViewStyle:(NSInteger)s;
- (void)setProgress:(float)p animated:(BOOL)a;
- (void)setProgressTintColor:(UIColor *)c;
- (void)setTrackTintColor:(UIColor *)c;
@end
@interface UIScreen : NSObject
+ (UIScreen *)mainScreen;
- (CGRect)bounds;
@end
@interface UIDevice : NSObject
+ (UIDevice *)currentDevice;
- (void)setBatteryMonitoringEnabled:(BOOL)b;
- (float)batteryLevel;
- (NSInteger)batteryState;
@end
@interface UIApplication : UIResponder
+ (UIApplication *)sharedApplication;
- (void)setIdleTimerDisabled:(BOOL)b;
@end
@interface UIViewController : UIResponder
- (UIView *)view;
- (void)viewDidLoad;
- (void)viewDidLayoutSubviews;
@end

int UIApplicationMain(int argc, char **argv, NSString *principal, NSString *delegate);
void UIGraphicsBeginImageContextWithOptions(CGSize size, BOOL opaque, CGFloat scale);
CGContextRef UIGraphicsGetCurrentContext(void);
UIImage *UIGraphicsGetImageFromCurrentImageContext(void);
void UIGraphicsEndImageContext(void);
NSData *UIImagePNGRepresentation(UIImage *image);

/* the C library, as far as it is used */
typedef struct __sFILE FILE;
typedef long time_t;
FILE *fopen(const char *, const char *);
int fclose(FILE *);
char *fgets(char *, int, FILE *);
int fprintf(FILE *, const char *, ...);
int snprintf(char *, unsigned long, const char *, ...);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, unsigned long);
unsigned long strlen(const char *);
char *strncpy(char *, const char *, unsigned long);
void *memset(void *, int, unsigned long);
long strtol(const char *, char **, int);
time_t time(time_t *);
int access(const char *, int);
int unlink(const char *);
int rename(const char *, const char *);
