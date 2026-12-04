// SPDX-License-Identifier: MIT
/*
 * slate-readback -- what one frame's way back from the GPU costs.
 *
 * Slate's EGL presents a window by copying the rendered image into the
 * window's (ashmem) buffer.  This times the parts of that on a
 * 1024 x 768 RGBA render target: the render itself (a clear and one
 * triangle, to glFinish), glReadPixels of the whole of it (the driver's
 * map and a copy out of the GPU's memory), and for comparison a memcpy of
 * as many bytes between two ordinary buffers.
 *
 *   slate-readback [FRAMES]
 */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define W 1024
#define H 768

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static GLuint shader(GLenum type, const char *src)
{
	GLuint s = glCreateShader(type);

	glShaderSource(s, 1, &src, NULL);
	glCompileShader(s);
	return s;
}

int main(int argc, char **argv)
{
	static const EGLint ctx_attrs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
	static const GLfloat tri[] = { -0.8f, -0.8f, 0.8f, -0.8f, 0.0f, 0.8f };
	int frames = argc > 1 ? atoi(argv[1]) : 30, wrong = 0;
	double t_render = 0, t_read = 0, t_copy = 0, t;
	PFNEGLGETPLATFORMDISPLAYEXTPROC get_display;
	uint8_t *px = malloc(W * H * 4), *other = malloc(W * H * 4);
	EGLDisplay dpy;
	EGLContext ctx;
	GLuint tex, fbo, prog;

	get_display = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
	if (!get_display || !px || !other)
		return 1;
	dpy = get_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
	if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, NULL, NULL) || !eglBindAPI(EGL_OPENGL_ES_API))
		return 1;
	ctx = eglCreateContext(dpy, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, ctx_attrs);
	if (ctx == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx))
		return 1;
	printf("GL_RENDERER %s\n", glGetString(GL_RENDERER));

	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glGenFramebuffers(1, &fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
		return 1;
	prog = glCreateProgram();
	glAttachShader(prog, shader(GL_VERTEX_SHADER,
		"attribute vec2 p; void main() { gl_Position = vec4(p, 0.0, 1.0); }"));
	glAttachShader(prog, shader(GL_FRAGMENT_SHADER,
		"precision mediump float; uniform vec4 c; void main() { gl_FragColor = c; }"));
	glBindAttribLocation(prog, 0, "p");
	glLinkProgram(prog);
	glUseProgram(prog);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, tri);
	glEnableVertexAttribArray(0);
	glViewport(0, 0, W, H);

	for (int i = -2; i < frames; i++) {	/* two frames to warm up */
		const float g = (i & 7) / 7.0f;
		const uint8_t want = (uint8_t)(g * 255.0f + 0.5f);
		const uint8_t *mid = px + ((H / 2) * W + W / 2) * 4;
		double a, b, c;

		a = now();
		glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		glUniform4f(glGetUniformLocation(prog, "c"), 1.0f, g, 0.0f, 1.0f);
		glDrawArrays(GL_TRIANGLES, 0, 3);
		glFinish();
		b = now();
		glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px);
		c = now();
		if (mid[0] != 255 || abs(mid[1] - want) > 1 || mid[2] != 0 || px[2] != 255 || px[0] != 0)
			wrong++;
		t = now();
		memcpy(other, px, W * H * 4);
		if (i >= 0) {
			t_render += b - a;
			t_read += c - b;
			t_copy += now() - t;
		}
	}
	printf("%d frames of %d x %d: render %.1f ms, read back %.1f ms, "
	       "(memcpy of the same in ordinary memory %.1f ms); %d wrong\n",
	       frames, W, H, t_render / frames, t_read / frames, t_copy / frames, wrong);
	return wrong != 0;
}
