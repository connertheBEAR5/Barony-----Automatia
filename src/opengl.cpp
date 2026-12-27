/*-------------------------------------------------------------------------------

	BARONY
	File: opengl.cpp
	Desc: contains all drawing functions for opengl

	Copyright 2013-2016 (c) Turning Wheel LLC, all rights reserved.
	See LICENSE for details.

-------------------------------------------------------------------------------*/

#include "main.hpp"
#include "automatia_performance.hpp"
#include "draw.hpp"
#include "entity.hpp"
#include "files.hpp"
#include "items.hpp"
#include "ui/Text.hpp"
#include "ui/GameUI.hpp"
#include "interface/interface.hpp"
#include "interface/consolecommand.hpp"
#include "mod_tools.hpp"
#include "player.hpp"
#include "ui/MainMenu.hpp"
#include "init.hpp"
#include "ui/Image.hpp"
#ifndef EDITOR
#include "magic/illusion_magic.hpp"
#endif

static real_t getLightAtModifier = 1.0;
static real_t getLightAtAdder = 0.0;

static void applyOverdrawCameraRotation(
	view_t* camera,
	mat4x4_t& model,
	mat4x4_t& scratch,
	mat4x4_t& identity)
{
	if ( camera->useCustomMatrices )
	{
		(void)mul_mat(&scratch, &model, &camera->customOverdrawRotation);
		model = scratch;
		return;
	}

	const float rotx = 0.f; // roll
	const float roty = 360.0 - camera->ang * 180.0 / PI; // yaw
	const float rotz = 360.0 - camera->vang * 180.0 / PI; // pitch
	(void)rotate_mat(&scratch, &model, roty, &identity.y); model = scratch;
	(void)rotate_mat(&scratch, &model, rotz, &identity.z); model = scratch;
	(void)rotate_mat(&scratch, &model, rotx, &identity.x); model = scratch;
}

#ifndef EDITOR
static ConsoleVariable<bool> cvar_fullBright("/fullbright", false);
#endif

static void perspectiveGL(GLdouble fovY, GLdouble aspect, GLdouble zNear, GLdouble zFar)
{
	GLdouble fW, fH;

	fH = tan(fovY / 360 * PI) * zNear;
	fW = fH * aspect;

    GL_CHECK_ERR(glFrustum(-fW, fW, -fH, fH, zNear, zFar));
}

vec4_t vec4_copy(const vec4_t* v) {
	return vec4_t(v->x, v->y, v->z, v->w);
}

vec4_t* mul_mat_vec4(vec4_t* result, const mat4x4_t* m, const vec4_t* v) {
	result->x = m->x.x * v->x + m->y.x * v->y + m->z.x * v->z + m->w.x * v->w;
	result->y = m->x.y * v->x + m->y.y * v->y + m->z.y * v->z + m->w.y * v->w;
	result->z = m->x.z * v->x + m->y.z * v->y + m->z.z * v->z + m->w.z * v->w;
	result->w = m->x.w * v->x + m->y.w * v->y + m->z.w * v->z + m->w.w * v->w;
	return result;
}

vec4_t* add_vec4(vec4_t* result, const vec4_t* a, const vec4_t* b) {
	result->x = a->x + b->x;
	result->y = a->y + b->y;
	result->z = a->z + b->z;
	result->w = a->w + b->w;
	return result;
}

vec4_t* sub_vec4(vec4_t* result, const vec4_t* a, const vec4_t* b) {
	result->x = a->x - b->x;
	result->y = a->y - b->y;
	result->z = a->z - b->z;
	result->w = a->w - b->w;
	return result;
}

vec4_t* mul_vec4(vec4_t* result, const vec4_t* a, const vec4_t* b) {
	result->x = a->x * b->x;
	result->y = a->y * b->y;
	result->z = a->z * b->z;
	result->w = a->w * b->w;
	return result;
}

vec4_t* div_vec4(vec4_t* result, const vec4_t* a, const vec4_t* b) {
	result->x = a->x / b->x;
	result->y = a->y / b->y;
	result->z = a->z / b->z;
	result->w = a->w / b->w;
	return result;
}

vec4_t* pow_vec4(vec4_t* result, const vec4_t* v, float f) {
	result->x = v->x * f;
	result->y = v->y * f;
	result->z = v->z * f;
	result->w = v->w * f;
	return result;
}

float dot_vec4(const vec4_t* a, const vec4_t* b) {
	return a->x * b->x + a->y * b->y + a->z * b->z + a->w * b->w;
}

vec4_t* cross_vec3(vec4_t* result, const vec4_t* a, const vec4_t* b) {
	result->x = a->y * b->z - a->z * b->y;
	result->y = a->z * b->x - a->x * b->z;
	result->z = a->x * b->y - a->y * b->x;
	return result;
}

vec4_t* cross_vec4(vec4_t* result, const vec4_t* a, const vec4_t* b) {
	result->x = a->y * b->z - a->z * b->y;
	result->y = a->z * b->w - a->w * b->z;
	result->z = a->w * b->x - a->x * b->w;
	result->w = a->x * b->y - a->y * b->x;
	return result;
}

float length_vec4(const vec4_t* v) {
	return sqrtf(v->x * v->x + v->y * v->y + v->z * v->z + v->w * v->w);
}

vec4_t* normal_vec4(vec4_t* result, const vec4_t* v) {
	float length = length_vec4(v);
	result->x = v->x / length;
	result->y = v->y / length;
	result->z = v->z / length;
	result->w = v->w / length;
	return result;
}

mat4x4_t* mul_mat(mat4x4_t* result, const mat4x4_t* m1, const mat4x4_t* m2) {
	vec4 v[6];
	(void)add_vec4(
		&result->x,
		add_vec4(&v[0], pow_vec4(&v[1], &m1->x, m2->x.x), pow_vec4(&v[2], &m1->y, m2->x.y)),
		add_vec4(&v[3], pow_vec4(&v[4], &m1->z, m2->x.z), pow_vec4(&v[5], &m1->w, m2->x.w))
	);
	(void)add_vec4(
		&result->y,
		add_vec4(&v[0], pow_vec4(&v[1], &m1->x, m2->y.x), pow_vec4(&v[2], &m1->y, m2->y.y)),
		add_vec4(&v[3], pow_vec4(&v[4], &m1->z, m2->y.z), pow_vec4(&v[5], &m1->w, m2->y.w))
	);
	(void)add_vec4(
		&result->z,
		add_vec4(&v[0], pow_vec4(&v[1], &m1->x, m2->z.x), pow_vec4(&v[2], &m1->y, m2->z.y)),
		add_vec4(&v[3], pow_vec4(&v[4], &m1->z, m2->z.z), pow_vec4(&v[5], &m1->w, m2->z.w))
	);
	(void)add_vec4(
		&result->w,
		add_vec4(&v[0], pow_vec4(&v[1], &m1->x, m2->w.x), pow_vec4(&v[2], &m1->y, m2->w.y)),
		add_vec4(&v[3], pow_vec4(&v[4], &m1->z, m2->w.z), pow_vec4(&v[5], &m1->w, m2->w.w))
	);
	return result;
}

mat4x4_t* translate_mat(mat4x4_t* result, const mat4x4_t* m, const vec4_t* v) {
    vec4_t t[5];
    result->x = m->x;
    result->y = m->y;
    result->z = m->z;
    (void)add_vec4(&result->w, &m->w,
        add_vec4(&t[0],
            add_vec4(&t[1],
                pow_vec4(&t[2], &m->x, v->x),
                pow_vec4(&t[3], &m->y, v->y)),
            pow_vec4(&t[4], &m->z, v->z)));
    return result;
}

mat4x4_t* rotate_mat(mat4x4_t* result, const mat4x4_t* m, float angle, const vec4_t* v) {
    const float a = (angle / 180.f) * PI;
    const float c = cos(a);
    const float s = sin(a);

    vec4_t axis; (void)normal_vec4(&axis, v);
    vec4_t temp; (void)pow_vec4(&temp, &axis, 1.f - c);

    mat4x4_t rotate;
    rotate.x.x = c + temp.x * axis.x;
    rotate.x.y = temp.x * axis.y + s * axis.z;
    rotate.x.z = temp.x * axis.z - s * axis.y;

    rotate.y.x = temp.y * axis.x - s * axis.z;
    rotate.y.y = c + temp.y * axis.y;
    rotate.y.z = temp.y * axis.z + s * axis.x;

    rotate.z.x = temp.z * axis.x + s * axis.y;
    rotate.z.y = temp.z * axis.y - s * axis.x;
    rotate.z.z = c + temp.z * axis.z;

    mat4x4_t t(0.f);
    (void)add_vec4(&result->x,
        add_vec4(&t.w, pow_vec4(&t.x, &m->x, rotate.x.x), pow_vec4(&t.y, &m->y, rotate.x.y)),
        pow_vec4(&t.z, &m->z, rotate.x.z));
    (void)add_vec4(&result->y,
        add_vec4(&t.w, pow_vec4(&t.x, &m->x, rotate.y.x), pow_vec4(&t.y, &m->y, rotate.y.y)),
        pow_vec4(&t.z, &m->z, rotate.y.z));
    (void)add_vec4(&result->z,
        add_vec4(&t.w, pow_vec4(&t.x, &m->x, rotate.z.x), pow_vec4(&t.y, &m->y, rotate.z.y)),
        pow_vec4(&t.z, &m->z, rotate.z.z));
    result->w = m->w;
    return result;
}

mat4x4_t* scale_mat(mat4x4_t* result, const mat4x4_t* m, const vec4_t* v) {
    (void)pow_vec4(&result->x, &m->x, v->x);
    (void)pow_vec4(&result->y, &m->y, v->y);
    (void)pow_vec4(&result->z, &m->z, v->z);
    result->w = m->w;
    return result;
}

mat4x4_t* ortho(mat4x4_t* result, float left, float right, float bot, float top, float near, float far) {
    *result = mat4x4(1.f);
    result->x.x = 2.f / (right - left);
    result->y.y = 2.f / (top - bot);
    result->z.z = 2.f / (far - near);
    result->w.x = -1.f;
    result->w.y = -1.f;
    return result;
}

mat4x4_t* frustum(mat4x4_t* result, float left, float right, float bot, float top, float near, float far) {
    *result = mat4x4(0.f);
    result->x.x = 2.f / (right - left);
    result->y.y = 2.f / (top - bot);
    // mat4x4_t stores OpenGL column vectors.  The asymmetric frustum
    // offsets therefore belong in column 2 (z.x/z.y), not in row 2 of
    // columns 0 and 1.  Symmetric desktop projections hid this mistake;
    // OpenXR supplies asymmetric per-eye FOVs, where the old placement
    // distorted each eye and made the stereo image impossible to fuse.
    result->z.x = (right + left) / (right - left);
    result->z.y = (top + bot) / (top - bot);
    result->z.z = -(far + near) / (far - near);
    result->z.w = -1.f;
    result->w.z = -(2.f * far * near) / (far - near);
    return result;
}

mat4x4_t* slow_perspective(mat4x4_t* result, float fov, float aspect, float near, float far) {
    const float h = tanf((fov / 180.f * (float)PI) / 2.f);
    const float w = h * aspect;
    return frustum(result, -w, w, -h, h, near, far);
}

mat4x4_t* fast_perspective(mat4x4_t* result, float fov, float aspect, float near, float far) {
    const float h = tanf((fov / 180.f * (float)PI) / 2.f);
    const float w = h * aspect;
    
    *result = mat4x4(0.f);
    result->x.x = 1.f / w;
    result->y.y = 1.f / h;
    result->z.z = -(far + near) / (far - near);
    result->z.w = -1.f;
    result->w.z = -(2.f * far * near) / (far - near);
    return result;
}

mat4x4_t* mat_from_array(mat4x4_t* result, float matArray[16])
{
    memcpy((void*)result, (const void*)matArray, sizeof(mat4x4_t));
	return result;
}

bool invertMatrix4x4(mat4x4_t* result, const mat4x4_t* m)
{
	float inv[16];

	inv[0] = m->y.y * m->z.z * m->w.w -
		m->y.y * m->z.w * m->w.z -
		m->z.y * m->y.z * m->w.w +
		m->z.y * m->y.w * m->w.z +
		m->w.y * m->y.z * m->z.w -
		m->w.y * m->y.w * m->z.z;

	inv[4] = -m->y.x * m->z.z * m->w.w +
		m->y.x * m->z.w * m->w.z +
		m->z.x * m->y.z * m->w.w -
		m->z.x * m->y.w * m->w.z -
		m->w.x * m->y.z * m->z.w +
		m->w.x * m->y.w * m->z.z;

	inv[8] = m->y.x * m->z.y * m->w.w -
		m->y.x * m->z.w * m->w.y -
		m->z.x * m->y.y * m->w.w +
		m->z.x * m->y.w * m->w.y +
		m->w.x * m->y.y * m->z.w -
		m->w.x * m->y.w * m->z.y;

	inv[12] = -m->y.x * m->z.y * m->w.z +
		m->y.x * m->z.z * m->w.y +
		m->z.x * m->y.y * m->w.z -
		m->z.x * m->y.z * m->w.y -
		m->w.x * m->y.y * m->z.z +
		m->w.x * m->y.z * m->z.y;

	inv[1] = -m->x.y * m->z.z * m->w.w +
		m->x.y * m->z.w * m->w.z +
		m->z.y * m->x.z * m->w.w -
		m->z.y * m->x.w * m->w.z -
		m->w.y * m->x.z * m->z.w +
		m->w.y * m->x.w * m->z.z;

	inv[5] = m->x.x * m->z.z * m->w.w -
		m->x.x * m->z.w * m->w.z -
		m->z.x * m->x.z * m->w.w +
		m->z.x * m->x.w * m->w.z +
		m->w.x * m->x.z * m->z.w -
		m->w.x * m->x.w * m->z.z;

	inv[9] = -m->x.x * m->z.y * m->w.w +
		m->x.x * m->z.w * m->w.y +
		m->z.x * m->x.y * m->w.w -
		m->z.x * m->x.w * m->w.y -
		m->w.x * m->x.y * m->z.w +
		m->w.x * m->x.w * m->z.y;

	inv[13] = m->x.x * m->z.y * m->w.z -
		m->x.x * m->z.z * m->w.y -
		m->z.x * m->x.y * m->w.z +
		m->z.x * m->x.z * m->w.y +
		m->w.x * m->x.y * m->z.z -
		m->w.x * m->x.z * m->z.y;

	inv[2] = m->x.y * m->y.z * m->w.w -
		m->x.y * m->y.w * m->w.z -
		m->y.y * m->x.z * m->w.w +
		m->y.y * m->x.w * m->w.z +
		m->w.y * m->x.z * m->y.w -
		m->w.y * m->x.w * m->y.z;

	inv[6] = -m->x.x * m->y.z * m->w.w +
		m->x.x * m->y.w * m->w.z +
		m->y.x * m->x.z * m->w.w -
		m->y.x * m->x.w * m->w.z -
		m->w.x * m->x.z * m->y.w +
		m->w.x * m->x.w * m->y.z;

	inv[10] = m->x.x * m->y.y * m->w.w -
		m->x.x * m->y.w * m->w.y -
		m->y.x * m->x.y * m->w.w +
		m->y.x * m->x.w * m->w.y +
		m->w.x * m->x.y * m->y.w -
		m->w.x * m->x.w * m->y.y;

	inv[14] = -m->x.x * m->y.y * m->w.z +
		m->x.x * m->y.z * m->w.y +
		m->y.x * m->x.y * m->w.z -
		m->y.x * m->x.z * m->w.y -
		m->w.x * m->x.y * m->y.z +
		m->w.x * m->x.z * m->y.y;

	inv[3] = -m->x.y * m->y.z * m->z.w +
		m->x.y * m->y.w * m->z.z +
		m->y.y * m->x.z * m->z.w -
		m->y.y * m->x.w * m->z.z -
		m->z.y * m->x.z * m->y.w +
		m->z.y * m->x.w * m->y.z;

	inv[7] = m->x.x * m->y.z * m->z.w -
		m->x.x * m->y.w * m->z.z -
		m->y.x * m->x.z * m->z.w +
		m->y.x * m->x.w * m->z.z +
		m->z.x * m->x.z * m->y.w -
		m->z.x * m->x.w * m->y.z;

	inv[11] = -m->x.x * m->y.y * m->z.w +
		m->x.x * m->y.w * m->z.y +
		m->y.x * m->x.y * m->z.w -
		m->y.x * m->x.w * m->z.y -
		m->z.x * m->x.y * m->y.w +
		m->z.x * m->x.w * m->y.y;

	inv[15] = m->x.x * m->y.y * m->z.z -
		m->x.x * m->y.z * m->z.y -
		m->y.x * m->x.y * m->z.z +
		m->y.x * m->x.z * m->z.y +
		m->z.x * m->x.y * m->y.z -
		m->z.x * m->x.z * m->y.y;

	float det = m->x.x * inv[0] + m->x.y * inv[4] + m->x.z * inv[8] + m->x.w * inv[12];

    if (det == 0.f) {
        return false;
    }

	det = 1.f / det;

    float* out = (float*)result;
    for (int i = 0; i < 16; ++i) {
        out[i] = inv[i] * det;
    }

	return true;
}

vec4_t project(
	const vec4_t* world,
	const mat4x4_t* model,
	const mat4x4_t* projview,
	const vec4_t* window
) {
	vec4 copy;
	vec4_t result = *world; result.w = 1.f;
	copy = vec4_copy(&result); mul_mat_vec4(&result, model, &copy);
	copy = vec4_copy(&result); mul_mat_vec4(&result, projview, &copy);

	vec4 half(0.5f);
	vec4 w(result.w);
	div_vec4(&result, &result, &w);
	mul_vec4(&result, &result, &half);
	add_vec4(&result, &result, &half);
	result.x = result.x * window->z + window->x;
	result.y = result.y * window->w + window->y;
	return result;
}

ClipResult project_clipped(
    const vec4_t* world,
    const mat4x4_t* model,
    const mat4x4_t* projview,
    const vec4_t* window
) {
    ClipResult clipResult;
    vec4_t& result = clipResult.clipped_coords;
    result = *world; result.w = 1.f;
    clipResult.isBehind = false;

    vec4 copy;
    copy = vec4_copy(&result); mul_mat_vec4(&result, model, &copy);
    copy = vec4_copy(&result); mul_mat_vec4(&result, projview, &copy);

    float w = result.w;
    if ( w < CLIPNEAR ) {
        w = CLIPNEAR;
        result.x *= CLIPFAR;
        result.y *= CLIPFAR;
        if ( result.z < -w ) {
            clipResult.direction = ClipResult::Direction::Behind;
            clipResult.isBehind = true;
        }
    }
    if ( result.x > w ) {
        const float factor = w / result.x;
        pow_vec4(&result, &result, factor);
        clipResult.direction = ClipResult::Direction::Right;
    }
    else if ( result.x < -w ) {
        const float factor = -w / result.x;
        pow_vec4(&result, &result, factor);
        clipResult.direction = ClipResult::Direction::Left;
    }
    if ( result.y > w ) {
        const float factor = w / result.y;
        pow_vec4(&result, &result, factor);
        clipResult.direction = ClipResult::Direction::Top;
    }
    else if ( result.y < -w ) {
        const float factor = -w / result.y;
        pow_vec4(&result, &result, factor);
        clipResult.direction = ClipResult::Direction::Bottom;
    }
    if ( result.z > w ) {
        const float factor = w / result.z;
        pow_vec4(&result, &result, factor);
        clipResult.direction = ClipResult::Direction::Front;
    }
    else if ( result.z < -w ) {
        const float factor = -w / result.z;
        pow_vec4(&result, &result, factor);
        clipResult.direction = ClipResult::Direction::Behind;
        clipResult.isBehind = true;
    }

    vec4 half(0.5f);
    vec4 div(w);
    div_vec4(&result, &result, &div);
    mul_vec4(&result, &result, &half);
    add_vec4(&result, &result, &half);
    result.x = result.x * window->z + window->x;
    result.y = result.y * window->w + window->y;
    return clipResult;
}

ClipResult project_clipped2(
    const vec4_t* world,
    const mat4x4_t* model,
    const mat4x4_t* projview,
    const vec4_t* window
) {
    ClipResult clipResult;
    vec4_t& result = clipResult.clipped_coords;
    result = *world; result.w = 1.f;
    clipResult.isBehind = false;

    vec4 copy;
    copy = vec4_copy(&result); mul_mat_vec4(&result, model, &copy);
    copy = vec4_copy(&result); mul_mat_vec4(&result, projview, &copy);

    float w = result.w;
    if ( w < CLIPNEAR ) {
        w = CLIPNEAR;
        if ( result.z < -w ) {
            clipResult.direction = ClipResult::Direction::Behind;
            clipResult.isBehind = true;
        }
    }
    if ( result.x > w ) {
        const float factor = w / result.x;
        pow_vec4(&result, &result, factor);
        clipResult.direction = ClipResult::Direction::Right;
    }
    else if ( result.x < -w ) {
        const float factor = -w / result.x;
        pow_vec4(&result, &result, factor);
        clipResult.direction = ClipResult::Direction::Left;
    }
    if ( result.y > w ) {
        const float factor = w / result.y;
        pow_vec4(&result, &result, factor);
        clipResult.direction = ClipResult::Direction::Top;
    }
    else if ( result.y < -w ) {
        const float factor = -w / result.y;
        pow_vec4(&result, &result, factor);
        clipResult.direction = ClipResult::Direction::Bottom;
    }
    if ( result.z > w ) {
        const float factor = w / result.z;
        pow_vec4(&result, &result, factor);
        clipResult.direction = ClipResult::Direction::Front;
    }
    else if ( result.z < -w ) {
        const float factor = -w / result.z;
        pow_vec4(&result, &result, factor);
        clipResult.direction = ClipResult::Direction::Behind;
        clipResult.isBehind = true;
    }

    vec4 half(0.5f);
    vec4 div(w);
    div_vec4(&result, &result, &div);
    mul_vec4(&result, &result, &half);
    add_vec4(&result, &result, &half);
    result.x = result.x * window->z + window->x;
    result.y = result.y * window->w + window->y;
    return clipResult;
}

vec4_t unproject(
	const vec4_t* screenCoords,
	const mat4x4_t* model,
	const mat4x4_t* projview,
	const vec4_t* window
) {
	vec4_t result = *screenCoords;
	result.x = (result.x - window->x) / window->z;
	result.y = (result.y - window->y) / window->w;

	vec4 half(0.5f);
	sub_vec4(&result, &result, &half);
	div_vec4(&result, &result, &half);

    vec4 copy;
    mat4x4_t inv;
    invertMatrix4x4(&inv, projview);
	copy = vec4_copy(&result); mul_mat_vec4(&result, &inv, &copy);
    
    vec4 w(result.w);
    div_vec4(&result, &result, &w);

	return result;
}

/*-------------------------------------------------------------------------------

	glDrawVoxel

	Draws a voxel model at the given world coordinates

-------------------------------------------------------------------------------*/

static void fillSmoothLightmap(
	int which,
	map_t& map,
	PlayableFloorId playableFloor,
	float updateScale = 1.f
)
{
#ifndef EDITOR
	if ( &map == &CompendiumEntries.compendiumMap )
	{
		return;
	}
#endif

	auto& lightmapBuffer = lightmapForPlayableFloor(
		which, playableFloor, map.width, map.height);
	auto& smoothedBuffer = lightmapSmoothedForPlayableFloor(
		which, playableFloor, map.width, map.height);
	auto* lightmap = lightmapBuffer.data();
	auto* lightmapSmoothed = smoothedBuffer.data();

	constexpr float epsilon = 1.f;
	constexpr float defaultSmoothRate = 4.f;

#ifndef EDITOR
	static ConsoleVariable<float> cvar_smoothingRate(
		"/lightupdate",
		defaultSmoothRate
	);

	const float smoothingRate =
		*cvar_smoothingRate;
#else
	const float smoothingRate =
		defaultSmoothRate;
#endif

const float rate =
	std::min(
		1.f,
		smoothingRate
			* updateScale
			* (1.f / fpsLimit)
	);
	const std::size_t layerArea =
		static_cast<std::size_t>(map.width)
		* static_cast<std::size_t>(map.height);
	const std::size_t paddedLayerArea =
		static_cast<std::size_t>(map.width + 2)
		* static_cast<std::size_t>(map.height + 2);

	for ( int layer = 0;
		layer < MAPLAYERS;
		++layer )
	{
		const std::size_t sourceLayerBase =
			static_cast<std::size_t>(layer) * layerArea;
		const std::size_t destinationLayerBase =
			static_cast<std::size_t>(layer) * paddedLayerArea;
		for ( int x = 0;
			x < map.width;
			++x )
		{
			const std::size_t sourceColumnBase =
				sourceLayerBase
				+ static_cast<std::size_t>(x)
					* static_cast<std::size_t>(map.height);
			const std::size_t destinationColumnBase =
				destinationLayerBase
				+ static_cast<std::size_t>(x + 1)
					* static_cast<std::size_t>(map.height + 2);
			std::size_t sourceIndex = sourceColumnBase;
			std::size_t destinationIndex = destinationColumnBase + 1;
			for ( int y = 0;
				y < map.height;
				++y, ++sourceIndex, ++destinationIndex )
			{
				auto& destination =
					lightmapSmoothed[
						destinationIndex
					];

				const auto& source =
					lightmap[sourceIndex];

				const float redDifference = source.x - destination.x;
				if ( fabsf(redDifference) < epsilon )
				{
					destination.x += redDifference;
				}
				else
				{
					destination.x += redDifference * rate;
				}

				const float greenDifference = source.y - destination.y;
				if ( fabsf(greenDifference) < epsilon )
				{
					destination.y += greenDifference;
				}
				else
				{
					destination.y += greenDifference * rate;
				}

				const float blueDifference = source.z - destination.z;
				if ( fabsf(blueDifference) < epsilon )
				{
					destination.z += blueDifference;
				}
				else
				{
					destination.z += blueDifference * rate;
				}

				auto& destinationAlpha =
					destination.w;

				const auto& sourceAlpha =
					source.w;

				const float alphaDifference =
					sourceAlpha
					- destinationAlpha;

				destinationAlpha +=
					alphaDifference * rate;
			}
		}
	}
	}
static inline bool testTileOccludes(
    const Sint32* floorTiles, int index) {
    const Uint64& t0 = *(Uint64*)&floorTiles[index];
    const Uint32& t1 = *(Uint32*)&floorTiles[index + 2];
    return (t0 & 0xffffffff00000000) // is floor != 0
        && (t0 & 0x00000000ffffffff) // is obstacle layer != 0
        && t1 // is ceiling != 0
        && (((t0 & 0xffffffff00000000) >> 32) != TRANSPARENT_TILE)  // is floor != TRANSPARENT_TILE
        && ((t0 & 0x00000000ffffffff) != TRANSPARENT_TILE)  // is obstacle layer != TRANSPARENT_TILE
        && (t1 != TRANSPARENT_TILE); // is ceiling != TRANSPARENT_TILE
}
static inline bool testLightLayerOccludes(
	const map_t& map,
	int x,
	int y,
	int layer,
	PlayableFloorId playableFloor = DEFAULT_PLAYABLE_FLOOR
)
{
	if ( x < 0
		|| y < 0
		|| x >= map.width
		|| y >= map.height )
	{
		return true;
	}

	layer =
		clampLightmapLayer(layer);

	const int index =
		layer
		+ y * MAPLAYERS
		+ x * map.height * MAPLAYERS;

	const Sint32* floorTiles = map.tilesForPlayableFloorRendering(playableFloor);
	if ( !floorTiles )
	{
		return true;
	}
	const Sint32 tile =
		floorTiles[index];

	return tile != 0
		&& tile != TRANSPARENT_TILE;
}
static void loadLightmapTexture(
	int which,
	map_t& map,
	PlayableFloorId playableFloor
)
{
	auto& smoothedBuffer = lightmapSmoothedForPlayableFloor(
		which, playableFloor, map.width, map.height);
	auto* lightmapSmoothed = smoothedBuffer.data();
	const Sint32* floorTiles = map.tilesForPlayableFloorRendering(playableFloor);
	static thread_local std::vector<Uint8> occludedTiles;
	const size_t occlusionRowStride =
		static_cast<size_t>(map.width + 2);
	const size_t occlusionTileCount =
		occlusionRowStride * static_cast<size_t>(map.height + 2);
	static thread_local const map_t* occlusionMap = nullptr;
	static thread_local const Sint32* occlusionFloorTiles = nullptr;
	static thread_local int occlusionWidth = 0;
	static thread_local int occlusionHeight = 0;
	static thread_local Uint32 occlusionTick = 0;
	static thread_local bool occlusionCacheValid = false;
	const bool reuseOcclusionMask =
		occlusionCacheValid
		&& occlusionMap == &map
		&& occlusionFloorTiles == floorTiles
		&& occlusionWidth == map.width
		&& occlusionHeight == map.height
		&& occlusionTick == ticks;
	if ( !reuseOcclusionMask )
	{
		occludedTiles.resize(occlusionTileCount);
		// 2 marks the padded border. Interior values remain 0/1 for the base
		// layer's occlusion state, so upper layers can still sample occluded tiles.
		std::fill(
			occludedTiles.begin(),
			occludedTiles.begin() + occlusionRowStride,
			2
		);
		std::fill(
			occludedTiles.begin() + occlusionTileCount - occlusionRowStride,
			occludedTiles.end(),
			2
		);
		if ( floorTiles )
		{
			const int tileColumnStride = MAPLAYERS * map.height;
			for ( int y = 0; y < map.height; ++y )
			{
				const size_t occlusionRow =
					static_cast<size_t>(y + 1) * occlusionRowStride + 1;
				occludedTiles[occlusionRow - 1] = 2;
				occludedTiles[occlusionRow + static_cast<size_t>(map.width)] = 2;
				int tileIndex = y * MAPLAYERS;
				for ( int x = 0; x < map.width; ++x )
				{
					occludedTiles[occlusionRow + static_cast<size_t>(x)] =
						testTileOccludes(floorTiles, tileIndex) ? 1 : 0;
					tileIndex += tileColumnStride;
				}
			}
		}
		else
		{
			for ( int y = 0; y < map.height; ++y )
			{
				const size_t occlusionRow =
					static_cast<size_t>(y + 1) * occlusionRowStride + 1;
				occludedTiles[occlusionRow - 1] = 2;
				occludedTiles[occlusionRow + static_cast<size_t>(map.width)] = 2;
				std::fill(
					occludedTiles.begin() + occlusionRow,
					occludedTiles.begin() + occlusionRow + static_cast<size_t>(map.width),
					1
				);
			}
		}
		occlusionMap = &map;
		occlusionFloorTiles = floorTiles;
		occlusionWidth = map.width;
		occlusionHeight = map.height;
		occlusionTick = ticks;
		occlusionCacheValid = true;
	}

static std::vector<float> pixels;

const size_t pixelCount =
	static_cast<size_t>(map.width)
	* static_cast<size_t>(map.height)
	* static_cast<size_t>(MAPLAYERS);
	const size_t mapLayerArea =
		static_cast<size_t>(map.width)
		* static_cast<size_t>(map.height);
	const size_t smoothedLayerArea =
		static_cast<size_t>(map.width + 2)
		* static_cast<size_t>(map.height + 2);
	const size_t smoothedColumnStride =
		static_cast<size_t>(map.height + 2);
	const size_t pixelRowStride =
		static_cast<size_t>(map.width) * 4;

pixels.resize(
	pixelCount * 4
);

#ifdef EDITOR
	const bool fullbright = false;
#else
	const bool fullbright =
		(&map
			== &CompendiumEntries.compendiumMap)
		? true
		: (
			conductGameChallenges[
				CONDUCT_CHEATS_ENABLED
			]
			? *cvar_fullBright
			: false
		);

	static ConsoleVariable<Vector4>
		cvar_shade_factor(
			"/light_shade_factor",
			{
				0.8f,
				0.8f,
				0.63f,
				0.f
			}
		);
#endif

	const float div = 1.f / 255.f;
        auto writePixel =
	[&](
		size_t pixelIndex,
		float r,
		float g,
		float b,
		float a
	)
	{
		pixels[pixelIndex + 0] = r;
		pixels[pixelIndex + 1] = g;
		pixels[pixelIndex + 2] = b;
		pixels[pixelIndex + 3] = a;
	};
	if ( fullbright )
	{
		std::fill(pixels.begin(), pixels.end(), 1.f);
	}
	else
	{
	for ( int layer = 0;
		layer < MAPLAYERS;
		++layer )
	{
		const size_t pixelLayerBase =
			static_cast<size_t>(layer) * mapLayerArea;
		const size_t smoothedLayerBase =
			static_cast<size_t>(layer) * smoothedLayerArea;
		const bool checkNeighbourOcclusion = layer == 0;
		for ( int x = 0;
			x < map.width;
			++x )
		{
			const size_t smoothedColumnBase =
				smoothedLayerBase
					+ static_cast<size_t>(x + 1) * smoothedColumnStride;
			const size_t pixelColumnBase =
				(pixelLayerBase + static_cast<size_t>(x)) * 4;
			size_t occlusionIndex =
				occlusionRowStride + static_cast<size_t>(x + 1);
			size_t pixelIndex = pixelColumnBase;
			size_t smoothedCenterIndex = smoothedColumnBase + 1;
			for ( int y = 0;
				y < map.height;
				++y,
				occlusionIndex += occlusionRowStride,
				pixelIndex += pixelRowStride,
				++smoothedCenterIndex )
			{
				const bool occluded =
					layer == 0
						&& occludedTiles[occlusionIndex];

				if ( occluded )
				{
                    writePixel(
                        pixelIndex,
                        0.f,
                        0.f,
                        0.f,
                        1.f
                    );

					continue;
				}

				vec4_t total = lightmapSmoothed[smoothedCenterIndex];

				float count = 1.f;

				auto addNeighbour =
					[&](
						size_t smoothedIndex,
						Uint8 neighbourOcclusion
					)
				{
					const bool neighbourOccluded =
						neighbourOcclusion == 2
						|| (checkNeighbourOcclusion && neighbourOcclusion == 1);

					if ( neighbourOccluded )
					{
						return;
					}

					const auto& neighbour =
						lightmapSmoothed[smoothedIndex];
					total.x += neighbour.x;
					total.y += neighbour.y;
					total.z += neighbour.z;
					total.w += neighbour.w;
					count += 1.f;
				};

				addNeighbour(
					smoothedCenterIndex + 1,
					occludedTiles[occlusionIndex + occlusionRowStride]
				);
				addNeighbour(
					smoothedCenterIndex + smoothedColumnStride,
					occludedTiles[occlusionIndex + 1]
				);
				addNeighbour(
					smoothedCenterIndex - 1,
					occludedTiles[occlusionIndex - occlusionRowStride]
				);
				addNeighbour(
					smoothedCenterIndex - smoothedColumnStride,
					occludedTiles[occlusionIndex - 1]
				);

				total.x =
					(total.x / count) * div;

				total.y =
					(total.y / count) * div;

				total.z =
					(total.z / count) * div;

				#ifndef EDITOR
// The original alpha-based shade pass was designed for the legacy
// ground lightmap. Layered lights already perform wall occlusion in
// lightSphereShadow(), so applying this alpha shade to upper layers
// can black out entire structural sections.
if ( layer == 0 && total.w > 0.01f )
{
	const float shade =
		std::min(
			1.f,
			(total.w / count)
				* div
		);

	total.x -=
		total.x
			* shade
			* cvar_shade_factor->x;

	total.y -=
		total.y
			* shade
			* cvar_shade_factor->y;

	total.z -=
		total.z
			* shade
			* cvar_shade_factor->z;
}
#endif

				total.w = 1.f;

writePixel(
	pixelIndex,
	total.x,
	total.y,
	total.z,
	total.w
);
			}
		}
	}
	}

	GL_CHECK_ERR(
		glActiveTexture(GL_TEXTURE1)
	);

	lightmapTexture[which]->loadFloat(
		pixels.data(),
		map.width,
		map.height * MAPLAYERS,
		true,
		false
	);

	lightmapTexture[which]->bind();

	GL_CHECK_ERR(
		glActiveTexture(GL_TEXTURE0)
	);
}
static void bindExistingLightmapTexture(int which)
{
	GL_CHECK_ERR(
		glActiveTexture(GL_TEXTURE1)
	);

	lightmapTexture[which]->bind();

	GL_CHECK_ERR(
		glActiveTexture(GL_TEXTURE0)
	);
}
static void updateChunks();

void beginGraphics() {
    // this runs exactly once each graphics frame.
    updateChunks();
}

#ifndef EDITOR
ConsoleVariable<float> cvar_fogDistance("/fog_distance", 0.f);
ConsoleVariable<Vector4> cvar_fogColor("/fog_color", {0.f, 0.f, 0.f, 0.f});
ConsoleVariable<float> cvar_fogRate("/fog_rate", 0.0);
ConsoleVariable<float> cvar_fogFade("/fog_fade", 0.0);
#endif

static void uploadUniforms(Shader& shader, float* proj, float* view, float* mapDims) {
    shader.bind();
    if (proj) { GL_CHECK_ERR(glUniformMatrix4fv(shader.uniform("uProj"), 1, false, proj)); }
    if (view) { GL_CHECK_ERR(glUniformMatrix4fv(shader.uniform("uView"), 1, false, view)); }
    if (mapDims) { GL_CHECK_ERR(glUniform2fv(shader.uniform("uMapDims"), 1, mapDims)); }
    //GL_CHECK_ERR(glUniform1ui(shader.uniform("uTicks"), (GLuint)ticks));
#ifdef EDITOR
    float fogDistance = 0.f;
    float fogColor[4] = { 1.f, 1.f, 1.f, 1.f };
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uFogColor"), 1, fogColor));
    GL_CHECK_ERR(glUniform1f(shader.uniform("uFogDistance"), fogDistance));
#else
    if (shader == spriteUIShader) {
        float fogDistance = 0.f;
        float fogColor[4] = { 1.f, 1.f, 1.f, 1.f };
        GL_CHECK_ERR(glUniform4fv(shader.uniform("uFogColor"), 1, fogColor));
        GL_CHECK_ERR(glUniform1f(shader.uniform("uFogDistance"), fogDistance));
    } else {
        auto fog_distance = *cvar_fogDistance;
        const float fogFade = *cvar_fogFade;
        const float fogRate = *cvar_fogRate;
        static bool fogAnimationCacheValid = false;
        static Uint32 fogAnimationCacheTick = 0;
        static float fogAnimationCacheFade = 0.f;
        static float fogAnimationCacheRate = 0.f;
        static float fogAnimationCacheMultiplier = 1.f;
        if ( !fogAnimationCacheValid
            || fogAnimationCacheTick != ticks
            || fogAnimationCacheFade != fogFade
            || fogAnimationCacheRate != fogRate )
        {
            fogAnimationCacheValid = true;
            fogAnimationCacheTick = ticks;
            fogAnimationCacheFade = fogFade;
            fogAnimationCacheRate = fogRate;
            fogAnimationCacheMultiplier = fogFade > 0.01f
                ? (1.0f - (fogFade / 2.0f)) + ((fogFade / 2.0f) * sin(fogRate * ticks * PI / 180.f))
                : 1.0f;
        }
        fog_distance *= fogAnimationCacheMultiplier;
        GL_CHECK_ERR(glUniform4fv(shader.uniform("uFogColor"), 1, (float*)&*cvar_fogColor));
        GL_CHECK_ERR(glUniform1f(shader.uniform("uFogDistance"), fog_distance));
    }
#endif
}

// hsv values:
// x = [0-360]
// y = [0-100]
// z = [0-100]
// w = [0-1]
static vec4_t* HSVtoRGB(vec4_t* result, const vec4_t* hsv){
    float h = fmodf(hsv->x, 360.f);
    if (h < 0.f) {
        h += 360.f;
    }
    const float s = hsv->y / 100.f;
    const float v = hsv->z / 100.f;
    const float C = s * v;
    const float X = C * (1.f - fabsf(fmodf(h/60.f, 2.f) - 1.f));
    const float m = v - C;
    float r, g, b;
    if (h >= 0 && h < 60) {
        r = C; g = X; b = 0;
    }
    else if(h >= 60 && h < 120) {
        r = X; g = C; b = 0;
    }
    else if(h >= 120 && h < 180) {
        r = 0; g = C; b = X;
    }
    else if(h >= 180 && h < 240) {
        r = 0; g = X; b = C;
    }
    else if(h >= 240 && h < 300) {
        r = X; g = 0; b = C;
    }
    else {
        r = C; g = 0; b = X;
    }
    result->x = r + m;
    result->y = g + m;
    result->z = b + m;
    result->w = hsv->w;
    return result;
}

#ifndef EDITOR
static ConsoleVariable<Vector4> cvar_color_mist_form("/color_mist_form", Vector4{ 0.6, 0.75, 0.0, 0.f });
static ConsoleVariable<Vector4> cvar_color_hologram("/color_hologram", Vector4{ 0.9, 0.2, 0.5, 0.f });
static ConsoleVariable<Vector4> cvar_color_force_shield("/color_force_shield", Vector4{ 0.8, 0.8, 0.0, 0.f });
static ConsoleVariable<Vector4> cvar_color_reflector_shield("/color_reflector_shield", Vector4{ 0.8, 0.8, 0.0, 0.f });
#endif

static int renderPlayerForCamera(const view_t* camera);

static void uploadLightUniforms(view_t* camera, Shader& shader, Entity* entity, int mode, bool remap) {
	const auto entityBehavior = entity->behavior;
	/*
	 * The light volume is packed as MAPLAYERS vertical slices in one 2D
	 * texture. Entity world position supplies map X/Y. Modern derived stacks
	 * select the canonical structural slice; legacy one-floor/isolated-FLOR
	 * entity rendering keeps the historical base slice. playableFloor is never
	 * substituted for physical height.
	 */
	GL_CHECK_ERR(glUniform1f(
		shader.uniform("uLightLayer"),
		static_cast<GLfloat>(entity->visualLightmapLayer())));
	GL_CHECK_ERR(glUniform1f(
		shader.uniform("uLightHeightOrigin"),
		static_cast<GLfloat>(-(entity->flags[OVERDRAW]
			? entity->z : entity->worldRenderZ()) * 2.0 - 1.0)));
    const float cameraPos[4] = {(float)camera->x * 32.f, -(float)camera->z, (float)camera->y * 32.f, 1.f};
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uCameraPos"), 1, cameraPos));
    if (mode == REALCOLORS) {
        if (remap) {
            bool doGrayScale = false;
            real_t grayScaleFactor = 0.0;
            if (entity->grayscaleGLRender > 0.001) {
                doGrayScale = true;
                grayScaleFactor = entity->grayscaleGLRender;
            }
            
            mat4x4_t remap(1.f);
            if (doGrayScale) {
                remap.x.x = 1.f / 3.f;
                remap.x.y = 1.f / 3.f;
                remap.x.z = 1.f / 3.f;
                remap.y.x = 1.f / 3.f;
                remap.y.y = 1.f / 3.f;
                remap.y.z = 1.f / 3.f;
                remap.z.x = 1.f / 3.f;
                remap.z.y = 1.f / 3.f;
                remap.z.z = 1.f / 3.f;
            }
            else if (entity->flags[USERFLAG2]) {
                if ((entityBehavior != &actMonster /*&& entity->noColorChangeAllyLimb < 0.01*/)
                    || monsterChangesColorWhenAlly(nullptr, entity)) {
                    // certain allies use G/B/R color map
                    remap = mat4x4_t(0.f);
                    remap.x.y = 1.f;
                    remap.y.z = 1.f;
                    remap.z.x = 1.f;

                    //remap.x.x = 0.8f; - desaturate option
                    //remap.y.y = 0.8f;
                    //remap.z.z = 0.8f;
                }
            }

#ifndef EDITOR
            if ( entity->mistformGLRender >= 0.45 )
            {
                auto& whichColor = (entity->mistformGLRender > 1.9) ? cvar_color_hologram
                    : (entity->mistformGLRender > 0.9) ? cvar_color_mist_form
                    : ((entity->mistformGLRender >= 0.4 && entity->mistformGLRender <= 0.6) ? cvar_color_reflector_shield
                    : (entity->mistformGLRender >= 0.2 && entity->mistformGLRender <= 0.4) ? cvar_color_force_shield
                    : cvar_color_mist_form);
                vec4_t hsv;
                hsv.y = 100.f; // saturation
                hsv.z = 100.f; // value
                hsv.w = 0.f;   // unused

                const auto amp = 360.0;
                hsv.x = whichColor->x * amp;
                HSVtoRGB(&remap.x, &hsv); // red

                hsv.x = whichColor->y * amp + 120;
                HSVtoRGB(&remap.y, &hsv); // green

                hsv.x = whichColor->z * amp + 240;
                HSVtoRGB(&remap.z, &hsv); // blue
            }
#endif

#ifndef EDITOR
            static ConsoleVariable<Vector4> cvar_colortest("/colortest", Vector4{1.f, 1.f, 1.f, 0.f});
            static bool colorTestSinCacheValid = false;
            static Uint32 colorTestSinCacheTick = 0;
            static real_t colorTestSinCache = 0.0;
            if ( cvar_colortest->w > 0.001f )
            {
                const auto period = TICKS_PER_SECOND * 3; // 3 seconds
                if ( !colorTestSinCacheValid
                    || colorTestSinCacheTick != ticks )
                {
                    const auto time = (ticks % period) / (real_t)period; // [0-1]
                    colorTestSinCache = sin(2 * PI * time);
                    colorTestSinCacheTick = ticks;
                    colorTestSinCacheValid = true;
                }

                remap.x.x *= (1.0 - 0.5 + 0.5 * colorTestSinCache * cvar_colortest->x);
                remap.y.y *= (1.0 - 0.5 + 0.5 * colorTestSinCache * cvar_colortest->y);
                remap.z.z *= (1.0 - 0.5 + 0.5 * colorTestSinCache * cvar_colortest->z);
            }
            static ConsoleVariable<bool> cvar_rainbowTest("/rainbowtest", false);
            static bool rainbowRemapCacheValid = false;
            static Uint32 rainbowRemapCacheTick = 0;
            static mat4x4_t rainbowRemapCache(0.f);
            if (*cvar_rainbowTest) {
                if ( !rainbowRemapCacheValid
                    || rainbowRemapCacheTick != ticks )
                {
                    rainbowRemapCache = mat4x4_t(0.f);
                    const auto period = TICKS_PER_SECOND * 3; // 3 seconds
                    const auto time = (ticks % period) / (real_t)period; // [0-1]
                    const auto amp = 360.0;

                    vec4_t hsv;
                    hsv.y = 100.f; // saturation
                    hsv.z = 100.f; // value
                    hsv.w = 0.f;   // unused

                    hsv.x = time * amp;
                    HSVtoRGB(&rainbowRemapCache.x, &hsv); // red

                    hsv.x = time * amp + 120;
                    HSVtoRGB(&rainbowRemapCache.y, &hsv); // green

                    hsv.x = time * amp + 240;
                    HSVtoRGB(&rainbowRemapCache.z, &hsv); // blue
                    rainbowRemapCacheTick = ticks;
                    rainbowRemapCacheValid = true;
                }
                remap = rainbowRemapCache;
            }
#endif
            GL_CHECK_ERR(glUniformMatrix4fv(shader.uniform("uColorRemap"), 1, false, (float*)&remap));
        }

	const int player = renderPlayerForCamera(camera);

        bool telepathy =
#ifdef EDITOR
            false;
#else
            /*(entity->monsterEntityRenderAsTelepath == 2 && player >= 0 && player < MAXPLAYERS)
            || */
            (entity->monsterEntityRenderAsTelepath && player >= 0 && player < MAXPLAYERS
            && players[player] && players[player]->entity
            && stats[player]->mask && stats[player]->mask->type == TOOL_BLINDFOLD_TELEPATHY);

        if ( !intro && player >= 0 && player < MAXPLAYERS && players[player] && players[player]->entity
            && (entity->goldTelepathy > 0 && entityBehavior == &actGoldBag && entity->goldTelepathy & (1 << player)
                || (entity->colliderTelepathy > 0 && entityBehavior == &actColliderDecoration && entity->colliderTelepathy & (1 << player))) )
        {
            telepathy = true;
        }
#endif
        if ( telepathy ) {
            const GLfloat factor[4] = { 1.f, 1.f, 1.f, 1.f, };
            GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightFactor"), 1, factor));

            Vector4 defaultLight{ 0.1f, 0.1f, 0.25f, 1.f };
#ifndef EDITOR
            static ConsoleVariable<Vector4> cvar_lightColor("/telepath_color", defaultLight);
            const auto& light = *cvar_lightColor;
#else
            const auto& light = defaultLight;
#endif
            GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightColor"), 1, (float*)&light));
        } else {
            const GLfloat light[4] = {
                (float)getLightAtModifier,
                (float)getLightAtModifier,
                (float)getLightAtModifier,
                1.f,
            };
            GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightFactor"), 1, light));
            GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightColor"), 1, (float*)&entity->lightBonus));
        }

        // highlighting
        bool highlightEntity = false;
        bool highlightEntityFromParent = false;
        highlightEntity = entity->bEntityHighlightedForPlayer(player);
        if (!highlightEntity && entity->parent != 0) {
            Entity* parent = uidToEntity(entity->parent);
            if (parent && parent->bEntityHighlightedForPlayer(player)) {
#ifndef EDITOR
                if ( parent->isInertMimic() )
                {
                    entity->highlightForUIGlow = (0.05 * (entity->ticks % 41));
                }
                else
#endif
                {
                    entity->highlightForUIGlow = parent->highlightForUIGlow;
                }
                highlightEntityFromParent = true;
                highlightEntity = highlightEntityFromParent;
            }
        }
        if (highlightEntity) {
            if (!highlightEntityFromParent) {
                entity->highlightForUIGlow = (0.05 * (entity->ticks % 41));
            }
            float highlight = entity->highlightForUIGlow;
            if (highlight > 1.f) {
                highlight = 1.f - (highlight - 1.f);
            }
            const GLfloat add[4] = {
                (highlight - .5f) * .05f,
                (highlight - .5f) * .05f,
                (highlight - .5f) * .05f,
                0.f };
            GL_CHECK_ERR(glUniform4fv(shader.uniform("uColorAdd"), 1, add));
        } else {
            constexpr GLfloat add[4] = { 0.f, 0.f, 0.f, 0.f };
            GL_CHECK_ERR(glUniform4fv(shader.uniform("uColorAdd"), 1, add));
        }
    } else {
        if (remap) {
            mat4x4_t empty(0.f);
            GL_CHECK_ERR(glUniformMatrix4fv(shader.uniform("uColorRemap"), 1, false, (float*)&empty));
        }
        
        constexpr GLfloat light[4] = { 0.f, 0.f, 0.f, 0.f };
        GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightFactor"), 1, light));
        GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightColor"), 1, light));
        
        GLfloat uidcolors[4];
        Uint32 uid = entity->getUID();
        uidcolors[0] = ((Uint8)(uid)) / 255.f;
        uidcolors[1] = ((Uint8)(uid >> 8)) / 255.f;
        uidcolors[2] = ((Uint8)(uid >> 16)) / 255.f;
        uidcolors[3] = ((Uint8)(uid >> 24)) / 255.f;
        GL_CHECK_ERR(glUniform4fv(shader.uniform("uColorAdd"), 1, uidcolors));
    }
}

const Vector4 defaultBrightness = {1.f, 1.f, 1.f, 1.f};
const float defaultGamma = 0.75f;           // default gamma level: 75%
const float defaultExposure = 0.5f;         // default exposure level: 50%
const float defaultAdjustmentRate = 0.1f;   // how fast your eyes adjust
const float defaultLimitHigh = 4.f;         // your aperture can increase to see something 4 times darker.
const float defaultLimitLow = 0.1f;         // your aperture can decrease to see something 10 times brighter.
constexpr float defaultLumaRed = 0.2126f;       // how much to weigh red light for luma (ITU 709)
constexpr float defaultLumaGreen = 0.7152f;     // how much to weigh green light for luma (ITU 709)
constexpr float defaultLumaBlue = 0.0722f;      // how much to weigh blue light for luma (ITU 709)
#ifndef NINTENDO
constexpr bool defaultMultithread = true;       // use multiple workers to collect luminance samples
constexpr float defaultSamples = 16384;         // how many samples (pixels) to gather from the framebuffer for average scene luminance
#else
constexpr bool defaultMultithread = false;
constexpr float defaultSamples = 4096;
#endif
#ifdef EDITOR
bool hdrEnabled = true;
#else
ConsoleVariable<Vector4> cvar_hdrBrightness("/hdr_brightness", defaultBrightness);
static ConsoleVariable<bool> cvar_hdrMultithread("/hdr_multithread", defaultMultithread);
ConsoleVariable<float> cvar_hdrExposure("/hdr_exposure", defaultExposure);
ConsoleVariable<float> cvar_hdrGamma("/hdr_gamma", defaultGamma);
ConsoleVariable<float> cvar_hdrAdjustment("/hdr_adjust_rate", defaultAdjustmentRate);
ConsoleVariable<float> cvar_hdrLimitHigh("/hdr_limit_high", defaultLimitHigh);
ConsoleVariable<float> cvar_hdrLimitLow("/hdr_limit_low", defaultLimitLow);
static ConsoleVariable<int> cvar_hdrSamples("/hdr_samples", defaultSamples);
static ConsoleVariable<Vector4> cvar_hdrLuma("/hdr_luma", Vector4{defaultLumaRed, defaultLumaGreen, defaultLumaBlue, 0.f});
bool hdrEnabled = true;
#endif

static int oldViewport[4];
static float fogFadeAmount[MAXPLAYERS] = { 0.5f };
void glBeginCamera(view_t* camera, bool useHDR, map_t& map)
{
    if (!camera) {
        return;
    }
    
    // setup viewport
#ifdef EDITOR
    const bool hdr = useHDR;
    const auto fog_color = Vector4{0.f, 0.f, 0.f, 0.f};
#else
    const bool hdr = useHDR ? *MainMenu::cvar_hdrEnabled : false;
    auto fog_color = *cvar_fogColor;
    fog_color.x *= fog_color.w;
    fog_color.y *= fog_color.w;
    fog_color.z *= fog_color.w;
    fog_color.w = 1.f;
#endif
    
	int lightmapIndex = 0;
	int player = camera->renderPlayer;
	if ( player >= 0 && player < MAXPLAYERS )
	{
		lightmapIndex = player + 1;
	}
	for ( int c = 0; c < MAXPLAYERS; ++c ) {
		if ( player < 0 && camera == &cameras[c] ) {
			lightmapIndex = c + 1;
			player = c;
			break;
        }
    }
    const PlayableFloorId renderFloor = getCameraPlayableFloor(camera);

    if (hdr) {
        const int numFbs = sizeof(view_t::fb) / sizeof(view_t::fb[0]);
        const int fbIndex = camera->drawnFrames % numFbs;
        camera->fb[fbIndex].init(camera->winw, camera->winh, GL_LINEAR, GL_LINEAR);
        camera->fb[fbIndex].bindForWriting();
        GL_CHECK_ERR(glClearColor(fog_color.x, fog_color.y, fog_color.z, fog_color.w));
        GL_CHECK_ERR(glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT));
        GL_CHECK_ERR(glScissor(0, 0, camera->winw, camera->winh));
    } else {
#ifndef EDITOR
        if ( *cvar_fogDistance > 0.f && player == 0 )
        {
            GL_CHECK_ERR(glClearColor(fog_color.x, fog_color.y, fog_color.z, fog_color.w));
            GL_CHECK_ERR(glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT));
        }
#endif
        GL_CHECK_ERR(glGetIntegerv(GL_VIEWPORT, oldViewport));
		const int viewportY = camera->externalRenderTarget
			? camera->winy
			: yres - camera->winh - camera->winy;
		GL_CHECK_ERR(glViewport(camera->winx, viewportY, camera->winw, camera->winh));
		GL_CHECK_ERR(glScissor(camera->winx, viewportY, camera->winw, camera->winh));
    }
    GL_CHECK_ERR(glEnable(GL_SCISSOR_TEST));
    GL_CHECK_ERR(glEnable(GL_DEPTH_TEST));
    
	const float aspect = (real_t)camera->winw / (real_t)camera->winh;

	// setup projection + view matrix (shader)
	mat4x4_t proj, view, view2, identity;
	if ( camera->useCustomMatrices )
	{
		proj = camera->customProjection;
		view = camera->customView;
		// External presentation backends supply the real projection for this
		// eye.  The first-person viewmodel is rendered through proj_hud, so a
		// generic symmetric desktop projection makes it drift toward the wrong
		// side of the headset whenever the eye FOV is asymmetric.  Reuse the
		// eye projection for VR so the weapon stays attached to the rendered
		// camera in both eyes.
		camera->proj_hud = camera->customProjection;
	}
	else
	{
		const float rotx = camera->vang * 180.f / PI; // get x rotation
		const float roty = (camera->ang - 3.f * PI / 2.f) * 180.f / PI; // get y rotation
		const float rotz = 0.f; // get z rotation
		vec4_t translate(-camera->x * 32.f, camera->z, -camera->y * 32.f, 0.f);
		(void)perspective(&proj, fov, aspect, CLIPNEAR, CLIPFAR);
		(void)perspective(&camera->proj_hud, 60.f, aspect, CLIPNEAR, CLIPFAR);
		(void)rotate_mat(&view, &view2, rotx, &identity.x); view2 = view;
		(void)rotate_mat(&view, &view2, roty, &identity.y); view2 = view;
		(void)rotate_mat(&view, &view2, rotz, &identity.z); view2 = view;
		(void)translate_mat(&view, &view2, &translate); view2 = view;
	}
    
    // store proj * view
    (void)mul_mat(&camera->projview, &proj, &view);
    camera->proj = proj;
    
    // set ambient lighting
    if ( camera->globalLightModifierActive ) {
        getLightAtModifier = camera->globalLightModifier;
    }
    else {
        getLightAtModifier = 1.0;
    }
    
    // lightmap dimensions
    vec4_t mapDims;
    mapDims.x = map.width;
    mapDims.y = map.height;
    
// Updating and uploading all 32 lightmap layers every rendered frame
// is expensive. Refresh each camera's lightmap every second frame.
static bool lightmapInitialized[MAXPLAYERS + 1] = {};
static int lightmapWidth[MAXPLAYERS + 1] = {};
static int lightmapHeight[MAXPLAYERS + 1] = {};
static PlayableFloorId lightmapPlayableFloor[MAXPLAYERS + 1] = {};

const bool lightmapDimensionsChanged =
	lightmapWidth[lightmapIndex] != map.width
	|| lightmapHeight[lightmapIndex] != map.height
	|| lightmapPlayableFloor[lightmapIndex] != renderFloor;

const bool updateLightmap =
	!lightmapInitialized[lightmapIndex]
	|| lightmapDimensionsChanged
	|| (camera->drawnFrames % 2 == 0);

if ( updateLightmap )
{
	fillSmoothLightmap(
		lightmapIndex,
		map,
		renderFloor,
		2.f
	);

	loadLightmapTexture(
		lightmapIndex,
		map,
		renderFloor
	);

	lightmapInitialized[lightmapIndex] = true;
	lightmapWidth[lightmapIndex] = map.width;
	lightmapHeight[lightmapIndex] = map.height;
	lightmapPlayableFloor[lightmapIndex] = renderFloor;
}
else
{
	bindExistingLightmapTexture(
		lightmapIndex
	);
}
    
#ifndef EDITOR
    float fogDistance = *cvar_fogDistance;
    if ( *cvar_fogDistance > 0.f )
    {
        static const std::array<float, 51> fogPerMultipliers = [] {
            std::array<float, 51> values{};
            for ( int per = 0; per <= 50; ++per )
            {
                values[per] = static_cast<float>(
                    0.5 + 0.5 * sin(sqrt(per / 50.0) * PI / 2));
            }
            return values;
        }();
        if ( player >= 0 )
        {
            if ( players[player]->entity )
            {
                Sint32 PER = std::min(50, std::max(0, statGetPER(stats[player], players[player]->entity)));
				if ( darkmap )
				{
					PER = std::min(3, PER);
				}
				const float mult = fogPerMultipliers[PER];
                const float fpsScale = getFPSScale(144.0);
                if ( mult > fogFadeAmount[player] )
                {
                    fogFadeAmount[player] = std::min(mult, fogFadeAmount[player] + 0.001f * fpsScale);
                }
                else
                {
                    fogFadeAmount[player] = std::max(mult, fogFadeAmount[player] - 0.001f * fpsScale);
                }
                *cvar_fogDistance *= fogFadeAmount[player];
            }
        }
    }
#endif

	// upload uniforms
    uploadUniforms(voxelShader, (float*)&proj, (float*)&view, (float*)&mapDims);
    uploadUniforms(voxelBrightShader, (float*)&proj, (float*)&view, nullptr);
    uploadUniforms(voxelDitheredShader, (float*)&proj, (float*)&view, (float*)&mapDims);
    uploadUniforms(voxelBrightDitheredShader, (float*)&proj, (float*)&view, (float*)&mapDims);
    uploadUniforms(worldShader, (float*)&proj, (float*)&view, (float*)&mapDims);
    uploadUniforms(worldDitheredShader, (float*)&proj, (float*)&view, (float*)&mapDims);
    uploadUniforms(worldDarkShader, (float*)&proj, (float*)&view, nullptr);
    uploadUniforms(skyShader, (float*)&proj, (float*)&view, nullptr);
    uploadUniforms(spriteShader, (float*)&proj, (float*)&view, (float*)&mapDims);
    uploadUniforms(spriteDitheredShader, (float*)&proj, (float*)&view, (float*)&mapDims);
    uploadUniforms(spriteBrightShader, (float*)&proj, (float*)&view, nullptr);
    uploadUniforms(spriteUIShader, (float*)&proj, (float*)&view, nullptr);

#ifndef EDITOR
    *cvar_fogDistance = fogDistance;
#endif
}

#include <thread>
#include <future>

void glEndCamera(view_t* camera, bool useHDR, map_t& map)
{
    if (!camera) {
        return;
    }
    
    GL_CHECK_ERR(glDisable(GL_DEPTH_TEST));
    GL_CHECK_ERR(glDisable(GL_SCISSOR_TEST));
    
#ifdef EDITOR
    const bool hdr = useHDR;
    const bool hdr_multithread = defaultMultithread;
    const float hdr_exposure = defaultExposure;
    const float hdr_gamma = defaultGamma;
    const Vector4& hdr_brightness = defaultBrightness;
    const float hdr_adjustment_rate = defaultAdjustmentRate;
    const float hdr_limit_high = defaultLimitHigh;
    const float hdr_limit_low = defaultLimitLow;
    const int hdr_samples = defaultSamples;
    const Vector4 hdr_luma{defaultLumaRed, defaultLumaGreen, defaultLumaBlue, 0.f};
#else
    const bool hdr = useHDR ? *MainMenu::cvar_hdrEnabled : false;
    const bool hdr_multithread = *cvar_hdrMultithread;
    const float hdr_exposure = *cvar_hdrExposure;
    const float hdr_gamma = *cvar_hdrGamma;
    const Vector4& hdr_brightness = *cvar_hdrBrightness;
    const float hdr_adjustment_rate = *cvar_hdrAdjustment;
    const float hdr_limit_high = *cvar_hdrLimitHigh;
    const float hdr_limit_low = *cvar_hdrLimitLow;
    const int hdr_samples = *cvar_hdrSamples;
    const Vector4 hdr_luma = *cvar_hdrLuma;
#endif
    
    const int numFbs = sizeof(view_t::fb) / sizeof(view_t::fb[0]);
    const int fbIndex = camera->drawnFrames % numFbs;
    
    if (hdr) {
        // update viewport
        camera->fb[fbIndex].unbindForWriting();
        GL_CHECK_ERR(glGetIntegerv(GL_VIEWPORT, oldViewport));
        GL_CHECK_ERR(glViewport(camera->winx, yres - camera->winh - camera->winy, camera->winw, camera->winh));
        
        // calculate luminance
        camera->fb[fbIndex].bindForReading();
        auto pixels = camera->fb[fbIndex].lock();
        if (pixels) {
            // functor for crawling through the framebuffer collecting samples
            auto fn = [](GLhalf* pixels, GLhalf* end, const int step) {
                std::array<float, 4> v{};
                if (step > 0) {
                    for (; pixels < end; pixels += step) {
                        const float p[4] = {
                            toFloat32(*(pixels + 0)),
                            toFloat32(*(pixels + 1)),
                            toFloat32(*(pixels + 2)),
                            toFloat32(*(pixels + 3)),
                        };
                        v[0] += p[0];
                        v[1] += p[1];
                        v[2] += p[2];
                        v[3] += p[3];
                    }
                }
                return v;
            };
            
            // collect samples
            std::array<float, 4> v{};
            int samplesCollected = 0;
            const int size = camera->winw * camera->winh * 4;
            const int sampleCount = std::max(1, hdr_samples);
            const int step = std::max(4, ((size / 4) / sampleCount) * 4);
            if (hdr_multithread) {
                // A small fixed worker cap avoids spawning a large number of
                // short-lived tasks for the fixed HDR sample budget.
                static const unsigned int reportedCores = std::thread::hardware_concurrency();
                const unsigned int cores = std::max(
                    1u,
                    std::min(4u, reportedCores)
                );
                static thread_local std::vector<std::future<std::array<float, 4>>> jobs;
                jobs.clear();
                const int section = ((size / cores) / 4) * 4;
                if (cores > 1 && section >= step) {
                    // spawn jobs to count samples
                    jobs.reserve(cores);
                    auto begin = pixels;
                    for (unsigned int c = 0; c < cores; ++c, begin += section) {
                        jobs.emplace_back(std::async(std::launch::async, fn,
                            begin, begin + section, step));
                        samplesCollected += section / step;
                    }

                    // add samples together
                    for (auto& job : jobs) {
                        if (job.valid()) {
                            auto r = job.get();
                            v[0] += r[0];
                            v[1] += r[1];
                            v[2] += r[2];
                            v[3] += r[3];
                        }
                    }
                } else {
                    v = fn(pixels, pixels + size, step);
                    samplesCollected = size / step;
                }
            } else {
                // synchronized sample collection
                v = fn(pixels, pixels + size, step);
                samplesCollected = size / step;
            }
            
            // calculate scene average luminance
            if (samplesCollected) {
                float luminance = v[0] * hdr_luma.x + v[1] * hdr_luma.y + v[2] * hdr_luma.z + v[3] * hdr_luma.w; // dot-product
                luminance = luminance / samplesCollected;
                const float rate = hdr_adjustment_rate / fpsLimit;
                if (camera->luminance > luminance) {
                    camera->luminance -= std::min(rate, camera->luminance - luminance);
                } else if (camera->luminance < luminance) {
                    camera->luminance += std::min(rate, luminance - camera->luminance);
                }
            }
        }
        camera->fb[fbIndex].unlock();
        const float exposure = std::min(std::max(hdr_limit_low, hdr_exposure / camera->luminance), hdr_limit_high);
        const auto& brightness = hdr_brightness;
        const float gamma = hdr_gamma * vidgamma;
        
        // blit framebuffer
        camera->fb[fbIndex].hdrDraw(brightness, gamma, exposure);
        camera->fb[fbIndex].unbindForReading();
        
        // revert viewport
        GL_CHECK_ERR(glViewport(oldViewport[0], oldViewport[1], oldViewport[2], oldViewport[3]));
    } else {
        GL_CHECK_ERR(glViewport(oldViewport[0], oldViewport[1], oldViewport[2], oldViewport[3]));
    }
    ++camera->drawnFrames;
}

static real_t entityRenderZ(const Entity* entity)
{
    if (!entity)
    {
        return 0.0;
    }
    if (!entity->flags[OVERDRAW])
    {
        return entity->worldRenderZ();
    }
    return entity->z;
}

static int renderPlayerForCamera(const view_t* camera)
{
	if ( !camera )
	{
		return -1;
	}
	if ( camera->renderPlayer >= 0 && camera->renderPlayer < MAXPLAYERS )
	{
		return camera->renderPlayer;
	}

	static thread_local const view_t* cachedCamera = nullptr;
	static thread_local int cachedPlayer = -1;
	if ( cachedCamera != camera )
	{
		cachedCamera = camera;
		cachedPlayer = -1;
		for ( int player = 0; player < MAXPLAYERS; ++player )
		{
			if ( &cameras[player] == camera )
			{
				cachedPlayer = player;
				break;
			}
		}
	}
	return cachedPlayer;
}

namespace
{
struct CustomVoxelDraw
{
    voxel_t* model = nullptr;
    polymodel_t* polyModel = nullptr;
};

thread_local CustomVoxelDraw customVoxelDraw;
}

void glDrawVoxel(view_t* camera, Entity* entity, int mode) {
	if (!camera || !entity) {
		return;
	}
	const auto entityBehavior = entity->behavior;

	// select model
    voxel_t* model = customVoxelDraw.model;
    int modelindex = -1;
    const bool customModel = model && customVoxelDraw.polyModel;
#ifndef EDITOR
	static ConsoleVariable<int> cvar_forceModel("/forcemodel", -1, "force all voxel models to use a specific index");
	if (!customModel) modelindex = *cvar_forceModel;
#endif
	if (!customModel && modelindex < 0) {
		modelindex = entity->sprite;
	}
	if (!customModel && modelindex >= 0 && modelindex < nummodels) {
		if (models[modelindex] != NULL) {
			model = models[modelindex];
		} else {
			model = models[0];
		}
	} else if (!customModel) {
		model = models[0];
		modelindex = 0;
	}
	if (!model || (!customModel && model == models[0])) {
		return; // don't draw green balls
	}
	const auto& polyModel = customModel
		? *customVoxelDraw.polyModel : polymodels[modelindex];
    
    // set GL state
	if (mode == REALCOLORS) {
        GL_CHECK_ERR(glEnable(GL_BLEND));
	}

	const int player = renderPlayerForCamera(camera);

    bool telepath =
#ifdef EDITOR
        false;
#else
        /*(entity->monsterEntityRenderAsTelepath == 2 && !intro)
        || */
        ((entity->monsterEntityRenderAsTelepath == 1 && !intro 
            && player >= 0 && player < MAXPLAYERS && players[player] && players[player]->entity
            && stats[player]->mask && stats[player]->mask->type == TOOL_BLINDFOLD_TELEPATHY));

        if ( !intro && player >= 0 && player < MAXPLAYERS && players[player] && players[player]->entity
            && (entity->goldTelepathy > 0 && entityBehavior == &actGoldBag && entity->goldTelepathy & (1 << player)
                || (entity->colliderTelepathy > 0 && entityBehavior == &actColliderDecoration && entity->colliderTelepathy & (1 << player))) )
        {
            telepath = true;
        }
#endif

    bool changedDepthRange = false;
	if (entity->flags[OVERDRAW] 
        || telepath
		|| modelindex == FOLLOWER_SELECTED_PARTICLE
		|| modelindex == FOLLOWER_TARGET_PARTICLE
        || (modelindex >= PINPOINT_PARTICLE_START && modelindex < PINPOINT_PARTICLE_END)) {
        changedDepthRange = true;
        GL_CHECK_ERR(glDepthRange(0, 0.1));
	}
    
    // bind shader
    auto& dither = entity->dithering[camera];
    auto& shader = !entity->flags[BRIGHT] && !telepath ?
        (dither.value < Entity::Dither::MAX ? voxelDitheredShader : voxelShader) :
        ((((entity->flags[INVISIBLE] && entity->flags[INVISIBLE_DITHER])
            || entity->mistformGLRender >= 0.45
            || entity->flags[INVISIBLE_DITHER])
            && dither.value < Entity::Dither::MAX) 
                ? voxelBrightDitheredShader : voxelBrightShader);
    shader.bind();
    
    // upload dither amount, if necessary
    if (&shader == &voxelDitheredShader || &shader == &voxelBrightDitheredShader) {
        GL_CHECK_ERR(glUniform1f(shader.uniform("uDitherAmount"),
            (float)((uint32_t)1 << (dither.value - 1)) / (1 << (Entity::Dither::MAX / 2 - 1))));
    }
    
    mat4x4_t m, t, i;
    vec4_t v;
    
    // model matrix
    float rotx, roty, rotz;
    if (entity->flags[OVERDRAW]) {
        v = vec4(camera->x * 32, -camera->z, camera->y * 32, 0);
        (void)translate_mat(&m, &t, &v); t = m;
        applyOverdrawCameraRotation(camera, m, t, i);
        GL_CHECK_ERR(glUniformMatrix4fv(shader.uniform("uProj"), 1, false, (float*)&camera->proj_hud));
    }

    v = vec4(entity->x * 2.f, -entityRenderZ(entity) * 2.f - 1, entity->y * 2.f, 0.f);
    (void)translate_mat(&m, &t, &v); t = m;

#ifndef EDITOR
    if ( (modelindex >= PINPOINT_PARTICLE_START && modelindex < PINPOINT_PARTICLE_END) && entityBehavior == &actParticlePinpointTarget )
    {
        // billboard
        (void)rotate_mat(&m, &t, entity->flags[OVERDRAW] ? -90.f :
            -90.f - camera->ang * (180.f / PI), &i.y); t = m;
    }
    else
#endif
    {
        rotx = entity->roll * 180.0 / PI; // roll
        roty = 360.0 - entity->yaw * 180.0 / PI; // yaw
        rotz = 360.0 - entity->pitch * 180.0 / PI; // pitch
        (void)rotate_mat(&m, &t, roty, &i.y); t = m; // yaw
        (void)rotate_mat(&m, &t, rotz, &i.z); t = m; // pitch
        (void)rotate_mat(&m, &t, rotx, &i.x); t = m; // roll
    }

    v = vec4(entity->focalx * 2.f, -entity->focalz * 2.f, entity->focaly * 2.f, 0.f);
    (void)translate_mat(&m, &t, &v); t = m;
    v = vec4(entity->scalex, entity->scaley, entity->scalez, 0.f);
    (void)scale_mat(&m, &t, &v); t = m;
    GL_CHECK_ERR(glUniformMatrix4fv(shader.uniform("uModel"), 1, false, (float*)&m)); // model matrix
    
    // upload light variables
    if (entity->flags[BRIGHT]) {
        mat4x4_t remap(1.f);
        if ( entity->mistformGLRender >= 0.45 )
        {
#ifndef EDITOR
            auto& whichColor = (entity->mistformGLRender > 1.9) ? cvar_color_hologram
                : (entity->mistformGLRender > 0.9) ? cvar_color_mist_form
                : ((entity->mistformGLRender >= 0.4 && entity->mistformGLRender <= 0.6) ? cvar_color_reflector_shield
                    : (entity->mistformGLRender >= 0.2 && entity->mistformGLRender <= 0.4) ? cvar_color_force_shield
                    : cvar_color_mist_form);
            vec4_t hsv;
            hsv.y = 100.f; // saturation
            hsv.z = 100.f; // value
            hsv.w = 0.f;   // unused

            const auto amp = 360.0;
            hsv.x = whichColor->x * amp;
            HSVtoRGB(&remap.x, &hsv); // red

            hsv.x = whichColor->y * amp + 120;
            HSVtoRGB(&remap.y, &hsv); // green

            hsv.x = whichColor->z * amp + 240;
            HSVtoRGB(&remap.z, &hsv); // blue
#endif
        }
        GL_CHECK_ERR(glUniformMatrix4fv(shader.uniform("uColorRemap"), 1, false, (float*)&remap));
        const float b = std::max(0.5f, camera->luminance * 4.f);
        const GLfloat factor[4] = { 1.f, 1.f, 1.f, 1.f };
        GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightFactor"), 1, factor));
        const GLfloat light[4] = { b, b, b, 1.f };
        GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightColor"), 1, light));
        const GLfloat empty[4] = { 0.f, 0.f, 0.f, 0.f };
        GL_CHECK_ERR(glUniform4fv(shader.uniform("uColorAdd"), 1, empty));
        const float cameraPos[4] = {(float)camera->x * 32.f, -(float)camera->z, (float)camera->y * 32.f, 1.f};
        GL_CHECK_ERR(glUniform4fv(shader.uniform("uCameraPos"), 1, cameraPos));
    } else {
        uploadLightUniforms(camera, shader, entity, mode, true);
    }
    
    // draw mesh
#ifdef VERTEX_ARRAYS_ENABLED
    GL_CHECK_ERR(glBindVertexArray(polyModel.vao));
#else
    GL_CHECK_ERR(glBindBuffer(GL_ARRAY_BUFFER, polyModel.vbo));
    GL_CHECK_ERR(glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr));
    GL_CHECK_ERR(glEnableVertexAttribArray(0));
    
    GL_CHECK_ERR(glBindBuffer(GL_ARRAY_BUFFER, polyModel.colors));
    GL_CHECK_ERR(glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, nullptr));
    GL_CHECK_ERR(glEnableVertexAttribArray(1));
    
    GL_CHECK_ERR(glBindBuffer(GL_ARRAY_BUFFER, polyModel.normals));
    GL_CHECK_ERR(glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 0, nullptr));
    GL_CHECK_ERR(glEnableVertexAttribArray(2));
#endif
    
    GL_CHECK_ERR(glDrawArrays(GL_TRIANGLES, 0, (int)(3 * polyModel.numfaces)));
    
#ifdef VERTEX_ARRAYS_ENABLED
    GL_CHECK_ERR(glBindVertexArray(polyModel.vao));
#else
    GL_CHECK_ERR(glDisableVertexAttribArray(0));
    GL_CHECK_ERR(glDisableVertexAttribArray(1));
    GL_CHECK_ERR(glDisableVertexAttribArray(2));
#endif

    /*
    if ( SDL_Surface* sprite = tiles[83] )
    {
        GL_CHECK_ERR(glActiveTexture(GL_TEXTURE2));
        GL_CHECK_ERR(glBindTexture(GL_TEXTURE_2D, texid[(long int)sprite->userdata]));
    }

    GL_CHECK_ERR(glActiveTexture(GL_TEXTURE0));*/

    // reset GL state
    if (entity->flags[OVERDRAW]) {
        GL_CHECK_ERR(glUniformMatrix4fv(shader.uniform("uProj"), 1, false, (float*)&camera->proj));
    }
    if (changedDepthRange) {
        GL_CHECK_ERR(glDepthRange(0, 1));
    }
    if (mode == REALCOLORS) {
        GL_CHECK_ERR(glDisable(GL_BLEND));
    }
}

void glDrawVoxelCustom(view_t* camera, Entity* entity, int mode,
    voxel_t* model, polymodel_t* polyModel)
{
    const CustomVoxelDraw previous = customVoxelDraw;
    customVoxelDraw = { model, polyModel };
    glDrawVoxel(camera, entity, mode);
    customVoxelDraw = previous;
}

/*-------------------------------------------------------------------------------

	glDrawSprite

	Draws a 2D sprite to represent an object in 3D

-------------------------------------------------------------------------------*/

Mesh spriteMesh = {
    {
        -.5f, -.5f, 0.f,
         .5f, -.5f, 0.f,
         .5f,  .5f, 0.f,
        -.5f, -.5f, 0.f,
         .5f,  .5f, 0.f,
        -.5f,  .5f, 0.f,
    }, // positions
    {
        0.f, 1.f,
        1.f, 1.f,
        1.f, 0.f,
        0.f, 1.f,
        1.f, 0.f,
        0.f, 0.f,
    }, // texcoords
    {} // colors
};

#ifndef EDITOR
static ConsoleVariable<GLfloat> cvar_enemybarDepthRange("/enemybar_depth_range", 0.5);
static ConsoleVariable<float> cvar_ulight_factor_min("/sprite_ulight_factor_min", 0.5f);
static ConsoleVariable<float> cvar_ulight_factor_max("/sprite_ulight_factor_max", 1.7f);
static ConsoleVariable<float> cvar_ulight_factor_mult("/sprite_ulight_factor_mult", 4.f);
#endif

void glDrawEnemyBarSprite(view_t* camera, int mode, int playerViewport, void* enemyHPBarDetails)
{
#ifndef EDITOR
    if (!camera || mode != REALCOLORS || !enemyHPBarDetails) {
		return;
	}
	auto enemybar = (EnemyHPDamageBarHandler::EnemyHPDetails*)enemyHPBarDetails;
	SDL_Surface* sprite = enemybar->worldSurfaceSprite;
	if (!sprite || !enemybar->worldTexture) {
		return;
	}

	// bind texture
	TempTexture* tex = enemybar->worldTexture;
	tex->bind();
    
    // bind shader
    GL_CHECK_ERR(glEnable(GL_BLEND));
    auto& shader = spriteUIShader;
    shader.bind();
    
    vec4_t v;
    mat4x4_t m, t;
    
    // model matrix
    const float height = (float)enemybar->worldZ - 6.f;
    const float drawOffsetY = enemybar->worldSurfaceSpriteStatusEffects ?
        enemybar->worldSurfaceSpriteStatusEffects->h / -2.f : 0.f;
    v = vec4((float)enemybar->worldX * 2.f, -height * 2.f, (float)enemybar->worldY * 2.f, 0.f);
    (void)translate_mat(&t, &m, &v); m = t;
    mat4x4_t i;
    (void)rotate_mat(&t, &m, -90.f - camera->ang * (180.f / PI), &i.y); m = t;
    (void)rotate_mat(&t, &m, -camera->vang * (180.f / PI), &i.x); m = t;
    float scale = 0.08;
    scale += (0.05f * ((*MainMenu::cvar_enemybar_scale / 100.f) - 1.f));
    v = vec4(scale * tex->w, scale * tex->h, scale * enemybar->screenDistance, 0.f);
    (void)scale_mat(&t, &m, &v); m = t;
    
    // don't update if dead target.
    if (enemybar->enemy_hp > 0) {
        // 0, 0, 0, 1.f is centre of rendered quad
        // therefore, the following represents the top
        vec4_t worldCoords;
        worldCoords.x = 0.f;
        worldCoords.y = .5f;
        worldCoords.z = 0.f;
        worldCoords.w = 1.f;
        
        const vec4_t window(camera->winx, camera->winy, camera->winw, camera->winh);
        float topOfWindow = window.w + window.y;
        const float factorY = (float)yres / Frame::virtualScreenY;
        if ( playerViewport >= 0 )
        {
            // sprite height >50 means status effects active, let the effect do the padding
            // otherwise push approx below XP bar, 26 pixels
            topOfWindow += factorY * (sprite->h > 50 ? 0 : -26); 
        }
        float pixelOffset = drawOffsetY;
		vec4_t screenCoordinates = project(&worldCoords, &m, &camera->projview, &window);
        if (screenCoordinates.y >= topOfWindow && screenCoordinates.z >= 0.f) {
            // above camera limit
			pixelOffset += fabs(screenCoordinates.y - topOfWindow);
            
		}

        if ( fabs(pixelOffset) > 0.001 )
        {
		    screenCoordinates.y -= pixelOffset;
            // convert back into worldCoords
		    vec4_t worldCoords2 = unproject(&screenCoordinates, &m, &camera->projview, &window);
            worldCoords2.y -= scale * tex->h * 0.5f;
            m.w = worldCoords2;
        }
	}

    // upload model matrix
    GL_CHECK_ERR(glUniformMatrix4fv(shader.uniform("uModel"), 1, false, (float*)&m));

    // update GL state
    GL_CHECK_ERR(glDepthRange(0, *cvar_enemybarDepthRange));
    GL_CHECK_ERR(glEnable(GL_BLEND));
    
    // upload light variables
    const float b = *cvar_hdrLimitLow > 1.f ?
        // fortress fog, limit the high compensation
        std::max(*MainMenu::cvar_hdrEnabled ? *cvar_ulight_factor_min : 1.f,
            std::min(camera->luminance * *cvar_ulight_factor_mult, *cvar_ulight_factor_max))
        :
        // standard levels
        std::max(*MainMenu::cvar_hdrEnabled ? *cvar_ulight_factor_min : 1.f, camera->luminance * *cvar_ulight_factor_mult);
    const GLfloat factor[4] = { 1.f, 1.f, 1.f, (float)enemybar->animator.fadeOut / 100.f };
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightFactor"), 1, factor));
    const GLfloat light[4] = { b, b, b, 1.f };
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightColor"), 1, light));
    const GLfloat empty[4] = { 0.f, 0.f, 0.f, 0.f };
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uColorAdd"), 1, empty));
    const float cameraPos[4] = {(float)camera->x * 32.f, -(float)camera->z, (float)camera->y * 32.f, 1.f};
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uCameraPos"), 1, cameraPos));


    // draw
    spriteMesh.draw();

    // reset GL state
    GL_CHECK_ERR(glDepthRange(0, 1));
    GL_CHECK_ERR(glDisable(GL_BLEND));
#endif // !EDITOR
}

void glDrawWorldDialogueSprite(view_t* camera, void* worldDialogue, int mode)
{
#ifndef EDITOR
	if (!camera || !worldDialogue || mode != REALCOLORS) {
		return;
	}
	auto dialogue = (Player::WorldUI_t::WorldTooltipDialogue_t::Dialogue_t*)worldDialogue;
	if (dialogue->alpha <= 0.0) {
		return;
	}
	SDL_Surface* sprite = nullptr;
	if (dialogue->dialogueTooltipSurface) {
        sprite = dialogue->dialogueTooltipSurface;
	} else {
        sprite = dialogue->blitDialogueTooltip();
	}
	if (!sprite) {
		return;
	}

	// The dialogue surface is cached by the UI object. Keep its GL texture
	// alongside that surface so a visible dialogue does not generate/delete a
	// texture on every camera draw.
	if ( !dialogue->dialogueTooltipTexture )
	{
		dialogue->dialogueTooltipTexture = new TempTexture();
	}
	TempTexture& tex = *dialogue->dialogueTooltipTexture;
	tex.loadIfChanged(sprite, false, true, dialogue->dialogueTooltipRevision);
	tex.bind();
    
    // depth range
    GL_CHECK_ERR(glDepthRange(0.f, .6f));
    
    // bind shader
    GL_CHECK_ERR(glEnable(GL_BLEND));
    auto& shader = spriteUIShader;
    shader.bind();
    
    vec4_t v;
    mat4x4_t m, t, i;
    
    // scale
    float scale = static_cast<float>(dialogue->drawScale);
    if (splitscreen) {
        scale += (0.05f * ((*MainMenu::cvar_worldtooltip_scale_splitscreen / 100.f) - 1.f));
    } else {
        scale += (0.05f * ((*MainMenu::cvar_worldtooltip_scale / 100.f) - 1.f));
    }
    
    // model matrix
    v = vec4(dialogue->x * 2, -(dialogue->z + dialogue->animZ) * 2 - 1, dialogue->y * 2, 0.f);
    (void)translate_mat(&m, &t, &v); t = m;
    (void)rotate_mat(&m, &t, -90.f - camera->ang * (180.f / PI), &i.y); t = m;
    (void)rotate_mat(&m, &t, -camera->vang * (180.f / PI), &i.x); t = m;
    v = vec4(scale * tex.w, scale * tex.h, scale, 0.f);
    (void)scale_mat(&m, &t, &v); t = m;
    
    // limit to top of screen:
    {
        // 0, 0, 0, 1.f is centre of rendered quad
        // therefore, the following represents the top
        vec4_t worldCoords;
        worldCoords.x = 0.f;
        worldCoords.y = .5f;
        worldCoords.z = 0.f;
        worldCoords.w = 1.f;
        
        const vec4_t window(camera->winx, camera->winy, camera->winw, camera->winh);
        const float topOfWindow = window.w + window.y;
        vec4_t screenCoordinates = project(&worldCoords, &m, &camera->projview, &window);
        if (screenCoordinates.y >= topOfWindow && screenCoordinates.z >= 0.f) {
            // above camera limit
            const float pixelOffset = fabs(screenCoordinates.y - topOfWindow);
            screenCoordinates.y -= pixelOffset;
            
            // convert back into worldCoords
            vec4_t worldCoords2 = unproject(&screenCoordinates, &m, &camera->projview, &window);
            worldCoords2.y -= scale * tex.h * 0.5f;
            m.w = worldCoords2;
        }
    }
    
    GL_CHECK_ERR(glUniformMatrix4fv(shader.uniform("uModel"), 1, false, (float*)&m)); // model matrix
    
    // upload light variables
    const float b = *cvar_hdrLimitLow > 1.f ?
        // fortress fog, limit the high compensation
        std::max(*MainMenu::cvar_hdrEnabled ? *cvar_ulight_factor_min : 1.f,
            std::min(camera->luminance * *cvar_ulight_factor_mult, *cvar_ulight_factor_max))
        :
        // standard levels
        std::max(*MainMenu::cvar_hdrEnabled ? *cvar_ulight_factor_min : 1.f, camera->luminance * *cvar_ulight_factor_mult);
    const GLfloat factor[4] = { 1.f, 1.f, 1.f, (float)dialogue->alpha };
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightFactor"), 1, factor));
    const GLfloat light[4] = { b, b, b, 1.f };
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightColor"), 1, light));
    const GLfloat empty[4] = { 0.f, 0.f, 0.f, 0.f };
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uColorAdd"), 1, empty));
    const float cameraPos[4] = {(float)camera->x * 32.f, -(float)camera->z, (float)camera->y * 32.f, 1.f};
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uCameraPos"), 1, cameraPos));

    // draw
    spriteMesh.draw();

    // reset GL state
    GL_CHECK_ERR(glDepthRange(0.f, 1.f));
    GL_CHECK_ERR(glDisable(GL_BLEND));
#endif
}

void glDrawWorldUISprite(view_t* camera, Entity* entity, int mode)
{
#ifndef EDITOR
	if (!camera || !entity || intro) {
		return;
	}
	if (mode != REALCOLORS) {
        return;
    }
	const auto entityBehavior = entity->behavior;

	// find player that this UI sprite is drawing for
	int player = renderPlayerForCamera(camera);
	Entity* tooltipParent = nullptr;
	if ( entityBehavior == &actSpriteWorldTooltip ) {
		if ( entity->worldTooltipIgnoreDrawing != 0 ) {
			return;
		}
		if (player >= 0 && player < MAXPLAYERS) {
            //if ( CalloutMenu[player].calloutMenuIsOpen() )
            //{
            //    real_t dx, dy;
            //    dx = camera->x * 16.0 - entity->x;
            //    dy = camera->y * 16.0 - entity->y;
            //    if ( sqrt(dx * dx + dy * dy) > 24.0 )
            //    {
            //        return; // too far, ignore drawing
            //    }
            //}
			if (entity->worldTooltipPlayer != player) {
				return;
			}
			if (entity->worldTooltipActive == 0 && entity->worldTooltipFadeDelay == 0) {
				return;
			}
		} else {
			return;
		}
		tooltipParent = entity->parent != 0
			? uidToEntity(entity->parent)
			: nullptr;
		if (!tooltipParent) {
			return;
		}
	}

	// bind texture
	TempTexture* tex = nullptr;
	SDL_Surface* sprite = nullptr;
	if (entityBehavior == &actSpriteWorldTooltip)
	{
		if ( player < 0 || player >= MAXPLAYERS )
		{
			return;
		}
		auto& worldTooltipItem = players[player]->worldUI.worldTooltipItem;
		tex = worldTooltipItem.itemWorldTooltipTexture;
		if ( !tex )
		{
			tex = new TempTexture();
			worldTooltipItem.itemWorldTooltipTexture = tex;
		}
		Entity* parent = tooltipParent;
		if (parent && parent->behavior == &actItem && (multiplayer != CLIENT
            || (multiplayer == CLIENT && (parent->itemReceivedDetailsFromServer != 0 || parent->skill[10] != 0))))
		{
			if ( worldTooltipItem.isItemEntitySameAsCurrent(*parent) )
			{
				sprite = worldTooltipItem.itemWorldTooltipSurface;
			}
			else
			{
				Item* item = newItemFromEntity(parent, true);
				if (!item) {
					return;
				}
				sprite = worldTooltipItem.blitItemWorldTooltip(item);
				worldTooltipItem.itemWorldTooltipSourceUid = sprite
					? parent->getUID()
					: 0;
				free(item);
			}
		}

		if (sprite) {
		    tex->loadIfChanged(sprite, false, true, worldTooltipItem.itemWorldTooltipRevision);
		    tex->bind();
		}
		else
		{
			// Preserve the old zero-sized draw when item details are unavailable,
			// without allowing a previous tooltip texture to remain visible.
			tex->w = 0;
			tex->h = 0;
		}
	}
	else {
		if (entity->sprite >= 0 && entity->sprite < numsprites) {
			if (sprites[entity->sprite] != NULL) {
				sprite = sprites[entity->sprite];
			} else {
				sprite = sprites[0];
			}
		} else {
			sprite = sprites[0];
		}
	}
    
    // depth range
    if (entity->flags[OVERDRAW]) {
        GL_CHECK_ERR(glDepthRange(0.1f, 0.2f));
    } else {
        GL_CHECK_ERR(glDepthRange(0.f, 0.6f));
    }
    
    // bind shader
    GL_CHECK_ERR(glEnable(GL_BLEND));
    auto& shader = spriteUIShader;
    shader.bind();
    
    vec4_t v;
    mat4x4_t m, t, i;
    
    // scale
    float scale = Player::WorldUI_t::WorldTooltipItem_t::WorldItemSettings_t::scaleMod;
    if ( splitscreen ) {
        scale += (0.05f * ((*MainMenu::cvar_worldtooltip_scale_splitscreen / 100.f) - 1.f));
    } else {
        scale += (0.05f * ((*MainMenu::cvar_worldtooltip_scale / 100.f) - 1.f));
    }

    const real_t zOffset = (entityBehavior == &actSpriteWorldTooltip
        && player >= 0 && players[player]->entity) ? players[player]->worldUI.modifiedTooltipDrawHeight : 0.0;

    // model matrix
    v = vec4(entity->x * 2, -(entityRenderZ(entity) + zOffset) * 2 - 1, entity->y * 2, 0.f);
    (void)translate_mat(&m, &t, &v); t = m;
    (void)rotate_mat(&m, &t, -90.f - camera->ang * (180.f / PI), &i.y); t = m;
    (void)rotate_mat(&m, &t, -camera->vang * (180.f / PI), &i.x); t = m;
    v = vec4((entity->scalex + scale) * tex->w, (entity->scalez + scale) * tex->h, (entity->scalez + scale), 0.f);
    (void)scale_mat(&m, &t, &v); t = m;
    GL_CHECK_ERR(glUniformMatrix4fv(shader.uniform("uModel"), 1, false, (float*)&m)); // model matrix
    
    // upload light variables
    const float b = *cvar_hdrLimitLow > 1.f ? 
        // fortress fog, limit the high compensation
        std::max(*MainMenu::cvar_hdrEnabled ? *cvar_ulight_factor_min : 1.f,
            std::min(camera->luminance * *cvar_ulight_factor_mult, *cvar_ulight_factor_max))
        : 
        // standard levels
        std::max(*MainMenu::cvar_hdrEnabled ? *cvar_ulight_factor_min : 1.f, camera->luminance * *cvar_ulight_factor_mult);

    const GLfloat factor[4] = { 1.f, 1.f, 1.f, (float)entity->worldTooltipAlpha };
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightFactor"), 1, factor));
    const GLfloat light[4] = { b, b, b, 1.f };
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightColor"), 1, light));
    const GLfloat empty[4] = { 0.f, 0.f, 0.f, 0.f };
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uColorAdd"), 1, empty));
    const float cameraPos[4] = {(float)camera->x * 32.f, -(float)camera->z, (float)camera->y * 32.f, 1.f};
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uCameraPos"), 1, cameraPos));
    

    // draw
    spriteMesh.draw();
    
	// reset GL state
    GL_CHECK_ERR(glDepthRange(0.f, 1.f));
    GL_CHECK_ERR(glDisable(GL_BLEND));
#endif
}

#ifndef EDITOR
static ConsoleVariable<GLfloat> cvar_dmgSpriteDepthRange("/dmg_sprite_depth_range", 0.49);
#endif // !EDITOR

void glDrawSprite(view_t* camera, Entity* entity, int mode)
{
    const auto entityBehavior = entity->behavior;
    // bind texture
    SDL_Surface* sprite;
    if (entity->sprite >= 0 && entity->sprite < numsprites) {
        if (sprites[entity->sprite] != nullptr) {
            sprite = sprites[entity->sprite];
        } else {
            sprite = sprites[0];
        }
    } else {
        sprite = sprites[0];
    }

    bool transparentDisableDepthBuffer = false;
#ifndef EDITOR
    if ( entityBehavior == &actMagicRangefinder ||
        (entityBehavior == &actSprite && entity->actSpriteUseCustomSurface > 0 && (entity->entityHasString("aoe_indicator"))) )
    {
        sprite = AOEIndicators_t::getSurface(entity->actSpriteUseCustomSurface);
        if ( !sprite )
        {
            return;
        }
        if ( auto tex = AOEIndicators_t::getTexture(entity->actSpriteUseCustomSurface) )
        {
            GL_CHECK_ERR(glBindTexture(GL_TEXTURE_2D, tex->texid));
            transparentDisableDepthBuffer = true;
        }
        else
        {
            return;
        }
    }
    else
#endif
    {
        GL_CHECK_ERR(glBindTexture(GL_TEXTURE_2D, texid[(long int)sprite->userdata]));
    }
    
    // set GL state
    if (mode == REALCOLORS) {
        GL_CHECK_ERR(glEnable(GL_BLEND));
    }
    if (entity->flags[OVERDRAW]) {
        GL_CHECK_ERR(glDepthRange(0, 0.1));
    }
    else
    {
        if ( entityBehavior == &actDamageGib ) {
#ifndef EDITOR
            GL_CHECK_ERR(glDepthRange(0.f, *cvar_dmgSpriteDepthRange));
#endif // !EDITOR
        }
    }
    
    // bind shader
    auto& dither = entity->dithering[camera];
    auto& shader = !entity->flags[BRIGHT] ?
        (dither.value < Entity::Dither::MAX ? spriteDitheredShader : spriteShader):
        spriteBrightShader;
    shader.bind();
    
    // upload dither amount, if necessary
    if (&shader == &spriteDitheredShader) {
        GL_CHECK_ERR(glUniform1f(shader.uniform("uDitherAmount"),
            (float)((uint32_t)1 << (dither.value - 1)) / (1 << (Entity::Dither::MAX / 2 - 1))));
    }
    
    vec4_t v;
    mat4x4_t m, t, i;
    
    // model matrix
    if (entity->flags[OVERDRAW]) {
        v = vec4(camera->x * 32, -camera->z, camera->y * 32, 0);
        (void)translate_mat(&m, &t, &v); t = m;
        applyOverdrawCameraRotation(camera, m, t, i);
        GL_CHECK_ERR(glUniformMatrix4fv(shader.uniform("uProj"), 1, false, (float*)&camera->proj_hud));
    }
    v = vec4(entity->x * 2.f, -entityRenderZ(entity) * 2.f - 1, entity->y * 2.f, 0.f);
    (void)translate_mat(&m, &t, &v); t = m;

    if ( (entity->actSpriteNoBillboard != 0 && entityBehavior == &actSprite) || entityBehavior == &actMagicRangefinder )
    {
        // dont draw billboard
        const float rotx = entity->roll * 180.0 / PI; // roll
        const float roty = 360.0 - entity->yaw * 180.0 / PI; // yaw
        const float rotz = 360.0 - entity->pitch * 180.0 / PI; // pitch
        (void)rotate_mat(&m, &t, roty, &i.y); t = m; // yaw
        (void)rotate_mat(&m, &t, rotz, &i.z); t = m; // pitch
        (void)rotate_mat(&m, &t, rotx, &i.x); t = m; // roll
    }
    else
    {
        // billboard
        (void)rotate_mat(&m, &t, entity->flags[OVERDRAW] ? -90.f :
            -90.f - camera->ang * (180.f / PI), &i.y); t = m;
    }

    v = vec4(entity->focalx * 2.f, -entity->focalz * 2.f, entity->focaly * 2.f, 0.f);
    (void)translate_mat(&m, &t, &v); t = m;
    v = vec4(entity->scalex * sprite->w, entity->scaley * sprite->h, entity->scalez, 0.f);
    (void)scale_mat(&m, &t, &v); t = m;
    GL_CHECK_ERR(glUniformMatrix4fv(shader.uniform("uModel"), 1, false, (float*)&m)); // model matrix
    
    // upload light variables
    if (entity->flags[BRIGHT]) {
#ifndef EDITOR
        const float b = *cvar_hdrLimitLow > 1.f ?
            // fortress fog, limit the high compensation
            std::max(*MainMenu::cvar_hdrEnabled ? *cvar_ulight_factor_min : 1.f,
                std::min(camera->luminance * *cvar_ulight_factor_mult, *cvar_ulight_factor_max))
            :
            // standard levels
            std::max(*MainMenu::cvar_hdrEnabled ? *cvar_ulight_factor_min : 1.f, camera->luminance * *cvar_ulight_factor_mult);
#else
        const float b = std::max(0.5f, camera->luminance * 4.f);
#endif
        const GLfloat factor[4] = { 1.f, 1.f, 1.f, 1.f };
        GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightFactor"), 1, factor));
        if ( entity->actSpriteUseAlpha != 0 && entityBehavior == &actSprite )
        {
            // use alpha
            const GLfloat light[4] = { b, b, b, (float)entity->fskill[1]};
            GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightColor"), 1, light));
        }
        else if ( entityBehavior == &actMagicRangefinder )
        {
            // use alpha
            const GLfloat light[4] = { b * (float)entity->fskill[1], b * (float)entity->fskill[2], b * (float)entity->fskill[3], (float)entity->fskill[0]};
            GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightColor"), 1, light));
        }
        else
        {
            const GLfloat light[4] = { b, b, b, 1.f };
            GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightColor"), 1, light));
        }
        const GLfloat empty[4] = { 0.f, 0.f, 0.f, 0.f };
        GL_CHECK_ERR(glUniform4fv(shader.uniform("uColorAdd"), 1, empty));
        const float cameraPos[4] = {(float)camera->x * 32.f, -(float)camera->z, (float)camera->y * 32.f, 1.f};
        GL_CHECK_ERR(glUniform4fv(shader.uniform("uCameraPos"), 1, cameraPos));
    } else {
        uploadLightUniforms(camera, shader, entity, mode, false);
    }

    if ( transparentDisableDepthBuffer )
    {
        GL_CHECK_ERR(glDepthMask(GL_FALSE));
    }

	// draw
    spriteMesh.draw();
    
    // reset GL state
    if (entity->flags[OVERDRAW]) {
        GL_CHECK_ERR(glUniformMatrix4fv(shader.uniform("uProj"), 1, false, (float*)&camera->proj));
    }
    if (mode == REALCOLORS) {
        GL_CHECK_ERR(glDisable(GL_BLEND));
    }
    if (entity->flags[OVERDRAW] || entityBehavior == &actDamageGib) {
        GL_CHECK_ERR(glDepthRange(0.f, 1.f));
    }

    if ( transparentDisableDepthBuffer )
    {
        GL_CHECK_ERR(glDepthMask(GL_TRUE));
    }
}

static void glDrawSpriteFromImageImpl(view_t* camera, Entity* entity, const char* text, int mode, bool useTextAsImgPath, bool rotate)
{
	if (!camera || !entity || !text || !*text) {
		return;
	}
	const auto entityBehavior = entity->behavior;

    // set color
	Uint32 color = makeColor(255, 255, 255, 255);
    if ( entityBehavior == &actDamageGib ) {
#ifndef EDITOR
        if ( !EnemyHPDamageBarHandler::bDamageGibTypesEnabled )
        {
            if ( text[0] == '+' )
            {
                color = hudColors.characterSheetGreen;
            }
        }
        else
        {
            color = entity->skill[6];
        }
#endif // !EDITOR
    }
	else if (entityBehavior == &actSpriteNametag) {
		color = entity->skill[1];
	}

    GLfloat w = 0.0;
    GLfloat h = 0.0;
    if ( useTextAsImgPath )
    {
        const char* imagePath = text;
        // Nametags and a few HUD markers resolve image paths for every visible
        // entity. Reuse the temporary prefix buffer so long names do not
        // allocate once per sprite draw.
        static thread_local std::string prefixedPath;
        if ( std::strchr(text, '*') == nullptr )
        {
            const std::size_t textLength = std::strlen(text);
            prefixedPath.clear();
            if ( prefixedPath.capacity() < textLength + 1 )
            {
                prefixedPath.reserve(textLength + 1);
            }
            prefixedPath.push_back('*');
            prefixedPath.append(text, textLength);
            imagePath = prefixedPath.c_str();
        }
        if ( auto imgGet = Image::get(imagePath) )
        {
            // bind texture
            GL_CHECK_ERR(glBindTexture(GL_TEXTURE_2D, imgGet->getTexID()));
            w = imgGet->getWidth();
            h = imgGet->getHeight();
        }
    }
	else
	{
	    auto rendered_text = Text::get(
            text, "fonts/pixel_maz.ttf#32#2",
		    color, makeColor(0, 0, 0, 255));
	    auto textureId = rendered_text->getTexID();

        // bind texture
        GL_CHECK_ERR(glBindTexture(GL_TEXTURE_2D, textureId));
        w = static_cast<GLfloat>(rendered_text->getWidth());
        h = static_cast<GLfloat>(rendered_text->getHeight());
    }
    if (mode == REALCOLORS) {
        GL_CHECK_ERR(glEnable(GL_BLEND));
    }
    
    // set GL state
	if (entity->flags[OVERDRAW]) {
        GL_CHECK_ERR(glDepthRange(0.f, 0.1f));
	} else {
		if (entityBehavior == &actDamageGib) {
#ifndef EDITOR
            GL_CHECK_ERR(glDepthRange(0.f, *cvar_dmgSpriteDepthRange));
#endif // !EDITOR
		}
		else if (entityBehavior != &actSpriteNametag) {
            GL_CHECK_ERR(glDepthRange(0.f, 0.98f));
		}
		else if (entityBehavior == &actSpriteNametag) {
            GL_CHECK_ERR(glDepthRange(0.f, 0.52f));
		}
	}
    
    // bind shader
    auto& shader = spriteUIShader;
    shader.bind();
    
    vec4_t v;
    mat4x4_t m, t, i;
    
    // model matrix
    if (entity->flags[OVERDRAW]) {
        v = vec4(camera->x * 32, -camera->z, camera->y * 32, 0);
        (void)translate_mat(&m, &t, &v); t = m;
        applyOverdrawCameraRotation(camera, m, t, i);
    }

    v = vec4(entity->x * 2.f, -entityRenderZ(entity) * 2.f - 1, entity->y * 2.f, 0.f);
    (void)translate_mat(&m, &t, &v); t = m;
    if ( rotate )
    {
        float rotx, roty, rotz;
        rotx = entity->roll * 180.0 / PI; // roll
        roty = 360.0 - entity->yaw * 180.0 / PI; // yaw
        rotz = 360.0 - entity->pitch * 180.0 / PI; // pitch
        (void)rotate_mat(&m, &t, roty, &i.y); t = m; // yaw
        (void)rotate_mat(&m, &t, rotz, &i.z); t = m; // pitch
        (void)rotate_mat(&m, &t, rotx, &i.x); t = m; // roll
    }
    else
    {
        (void)rotate_mat(&m, &t, entity->flags[OVERDRAW] ? -90.f :
            -90.f - camera->ang * (180.f / PI), &i.y); t = m;
    }
    v = vec4(entity->focalx * 2.f, -entity->focalz * 2.f, entity->focaly * 2.f, 0.f);
    (void)translate_mat(&m, &t, &v); t = m;
    v = vec4(entity->scalex * w, entity->scaley * h, entity->scalez, 0.f);
    (void)scale_mat(&m, &t, &v); t = m;
    GL_CHECK_ERR(glUniformMatrix4fv(shader.uniform("uModel"), 1, false, (float*)&m)); // model matrix
    
    // upload light variables
#ifndef EDITOR
    const float b = *cvar_hdrLimitLow > 1.f ?
        // fortress fog, limit the high compensation
        std::max(*MainMenu::cvar_hdrEnabled ? *cvar_ulight_factor_min : 1.f,
            std::min(camera->luminance * *cvar_ulight_factor_mult, *cvar_ulight_factor_max))
        :
        // standard levels
        std::max(*MainMenu::cvar_hdrEnabled ? *cvar_ulight_factor_min : 1.f, camera->luminance * *cvar_ulight_factor_mult);
#else
    const float b = std::max(0.5f, camera->luminance * 4.f);
#endif
    const GLfloat factor[4] = { 1.f, 1.f, 1.f, 1.f };
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightFactor"), 1, factor));
    const GLfloat light[4] = { b, b, b, 1.f };
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightColor"), 1, light));
    const GLfloat empty[4] = { 0.f, 0.f, 0.f, 0.f };
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uColorAdd"), 1, empty));
    const float cameraPos[4] = {(float)camera->x * 32.f, -(float)camera->z, (float)camera->y * 32.f, 1.f};
    GL_CHECK_ERR(glUniform4fv(shader.uniform("uCameraPos"), 1, cameraPos));

    // draw
    spriteMesh.draw();
    
    // reset GL state
    GL_CHECK_ERR(glDepthRange(0, 1));
    if (mode == REALCOLORS) {
        GL_CHECK_ERR(glDisable(GL_BLEND));
    }
}

void glDrawSpriteFromImage(view_t* camera, Entity* entity, const std::string& text, int mode, bool useTextAsImgPath, bool rotate)
{
	glDrawSpriteFromImageImpl(camera, entity, text.c_str(), mode, useTextAsImgPath, rotate);
}

void glDrawSpriteFromImage(view_t* camera, Entity* entity, const char* text, int mode, bool useTextAsImgPath, bool rotate)
{
	glDrawSpriteFromImageImpl(camera, entity, text, mode, useTextAsImgPath, rotate);
}

/*-------------------------------------------------------------------------------

	glDrawWorld

	Draws the current map from the given camera point

-------------------------------------------------------------------------------*/

static bool shouldDrawClouds(const map_t& map, int* cloudtile = nullptr, bool forceCheck = true) {
    bool clouds = false;
#ifdef EDITOR
    const bool fog = false;
#else
    const bool fog = *cvar_fogDistance > 0.f;
#endif
    if (!fog || forceCheck) {
        if (cloudtile) {
            *cloudtile = 77; // hell clouds
        }
        const bool authoredSky = !strncmp(map.name, "Hell", 4) || map.skybox != 0;
#ifdef EDITOR
        /*
         * Z3.4C: Zed must preview the map's authored sky independently of the
         * editor smooth-lighting toggle. The old condition returned false here
         * and Chunk::build() synthesized a stone ceiling even though the game
         * correctly rendered map.skybox.
         */
        const bool skyVisible = authoredSky;
#else
        const bool skyVisible = authoredSky && smoothlighting;
#endif
        if (skyVisible) {
            clouds = true;
            if (cloudtile) {
                if (strncmp(map.name, "Hell", 4)) {
                    // not a hell map, custom clouds
                    *cloudtile = map.skybox;
                }
            }
        }
    }
    return clouds;
}

static bool shouldGenerateFallbackCeiling(const bool cloudsVisible)
{
#ifdef EDITOR
    // The editor's 3D viewport is an inspection view. Synthetic dungeon roofs
    // hide the map when the camera is raised; authored ceiling tiles remain
    // part of the map geometry and are still rendered normally.
    (void)cloudsVisible;
    return false;
#else
    return !cloudsVisible;
#endif
}

#include "ui/Image.hpp"

std::unordered_map<PlayableFloorId, FloorChunkCache> chunksByPlayableFloor;

#ifdef AUTOMATIA_GAME_TEST_SEAMS
namespace
{
constexpr std::size_t MAX_CHUNK_TEST_SNAPSHOT_COUNT = 64;
GLuint chunkCacheTestObjectNames[MAX_CHUNK_TEST_SNAPSHOT_COUNT][5] = {};
GLint chunkCacheTestIndexCounts[MAX_CHUNK_TEST_SNAPSHOT_COUNT] = {};
std::size_t chunkCacheTestSnapshotCount = 0;
int chunkCacheTestFailureAfterSuccessfulBuilds = -1;
}

void automatiaSetChunkCacheFailureAfterBuildsForTesting(int count) noexcept
{
    chunkCacheTestFailureAfterSuccessfulBuilds = count;
}

std::size_t automatiaGetChunkCacheSnapshotCountForTesting() noexcept
{
    return chunkCacheTestSnapshotCount;
}

bool automatiaCopyChunkCacheSnapshotForTesting(
    std::size_t index, GLuint* names, std::size_t nameCount,
    GLint* indexCount) noexcept
{
    if (!names || nameCount < 5 || !indexCount
        || index >= chunkCacheTestSnapshotCount)
    {
        return false;
    }
    for (std::size_t object = 0; object < 5; ++object)
    {
        names[object] = chunkCacheTestObjectNames[index][object];
    }
    *indexCount = chunkCacheTestIndexCounts[index];
    return true;
}

FloorChunkCache* automatiaGetActiveChunkCacheForTesting(
    PlayableFloorId playableFloor) noexcept
{
    const auto found = chunksByPlayableFloor.find(playableFloor);
    return found == chunksByPlayableFloor.end() ? nullptr : &found->second;
}
#endif

static FloorChunkCache& chunkCacheForFloor(const PlayableFloorId playableFloor)
{
    return chunksByPlayableFloor[playableFloor];
}


constexpr float sky_size = CLIPFAR * 16.f;
constexpr float sky_htex_size = sky_size / 64.f;
constexpr float sky_ltex_size = sky_size / 32.f;
// Initial position before a map-specific height is calculated.
// The sky will be moved dynamically when map chunks are built.
constexpr float default_sky_height_lower =
    16.f + 32.f * (MAPLAYERS - 2);

constexpr float default_sky_height_upper =
    default_sky_height_lower + 1.f;
Mesh skyMesh = {
    {
        -sky_size, default_sky_height_upper, -sky_size,
         sky_size, default_sky_height_upper, -sky_size,
         sky_size, default_sky_height_upper,  sky_size,
        -sky_size, default_sky_height_upper, -sky_size,
         sky_size, default_sky_height_upper,  sky_size,
        -sky_size, default_sky_height_upper,  sky_size,

        -sky_size, default_sky_height_lower, -sky_size,
         sky_size, default_sky_height_lower, -sky_size,
         sky_size, default_sky_height_lower,  sky_size,
        -sky_size, default_sky_height_lower, -sky_size,
         sky_size, default_sky_height_lower,  sky_size,
        -sky_size, default_sky_height_lower,  sky_size,
    }, // positions
    {
        0.f, 0.f,
        sky_htex_size, 0.f,
        sky_htex_size, sky_htex_size,
        0.f, 0.f,
        sky_htex_size, sky_htex_size,
        0.f, sky_htex_size,

        0.f, 0.f,
        sky_ltex_size, 0.f,
        sky_ltex_size, sky_ltex_size,
        0.f, 0.f,
        sky_ltex_size, sky_ltex_size,
        0.f, sky_ltex_size,
    }, // texcoords
    {
        1.f, 1.f, 1.f, 1.f,
        1.f, 1.f, 1.f, 1.f,
        1.f, 1.f, 1.f, 1.f,
        1.f, 1.f, 1.f, 1.f,
        1.f, 1.f, 1.f, 1.f,
        1.f, 1.f, 1.f, 1.f,

        1.f, 1.f, 1.f, .5f,
        1.f, 1.f, 1.f, .5f,
        1.f, 1.f, 1.f, .5f,
        1.f, 1.f, 1.f, .5f,
        1.f, 1.f, 1.f, .5f,
        1.f, 1.f, 1.f, .5f,
    }, // colors
};
// Currently uploaded sky layer.
// Start at -1 so the first map forces a height calculation.
static int currentSkyLayer = -1;
static Uint32 currentSkyboxTile = 0;
static int currentSkyMapWidth = -1;
static int currentSkyMapHeight = -1;
static PlayableFloorId currentSkyPlayableFloor = DEFAULT_PLAYABLE_FLOOR;
// Additional empty layers between the highest structure and the sky plane.
constexpr int SKY_LAYER_CLEARANCE = 3;
// you can change the sky clearance to get a more "roomy" sky with higher values. 
/**
 * Finds the highest occupied tile layer above the original three layers.
 *
 * Layers:
 *   0 = floor
 *   1 = obstacle
 *   2 = original ceiling
 *   3-31 = additional map layers
 */
static int findHighestOccupiedSkyLayer(
    const map_t& map,
    PlayableFloorId playableFloor)
{
    // If there are no additional structures, layer 2 is treated as the
    // highest occupied layer.
    int highestOccupiedLayer = CEILINGLAYER;
    const Sint32* floorTiles = map.tilesForPlayableFloorRendering(playableFloor);
    if (!floorTiles)
    {
        return highestOccupiedLayer;
    }

    // Search from the highest possible layer so the first occupied tile is
    // already the answer and avoids scanning lower layers unnecessarily.
    for (int z = MAPLAYERS - 1; z >= FIRST_EXTRA_LAYER; --z)
    {
        for (int x = 0; x < map.width; ++x)
        {
            const int xBase = x * map.height * MAPLAYERS;
            for (int y = 0; y < map.height; ++y)
            {
                const int tileBase = xBase + y * MAPLAYERS;
                const int tile = floorTiles[tileBase + z];

                if (tile != 0
                    && tile != TRANSPARENT_TILE)
                {
                    return z;
                }
            }
        }
    }

    return highestOccupiedLayer;
}

/**
 * Moves the existing sky plane above the highest occupied map layer.
 *
 * This updates the mesh's CPU-side positions, then recreates its OpenGL
 * buffers only when the desired layer has changed.
 */
static void updateDynamicSkyHeight(
    const map_t& map,
    PlayableFloorId playableFloor)
{
        const bool changedMap =
        currentSkyboxTile != map.skybox
        || currentSkyMapWidth != map.width
        || currentSkyMapHeight != map.height
        || currentSkyPlayableFloor != playableFloor;

    if (changedMap)
    {
        currentSkyboxTile = map.skybox;
        currentSkyMapWidth = map.width;
        currentSkyMapHeight = map.height;
        currentSkyPlayableFloor = playableFloor;
        currentSkyLayer = -1;
    }
    const int highestOccupiedLayer =
        findHighestOccupiedSkyLayer(map, playableFloor);

    // Add some open space above the highest structure.
    // MAPLAYERS represents the virtual layer above real layer 31.
    const int desiredSkyLayer =
        std::min(
            highestOccupiedLayer + SKY_LAYER_CLEARANCE,
            MAPLAYERS
        );

    // Avoid destroying and rebuilding the same mesh unnecessarily.
    if (desiredSkyLayer == currentSkyLayer)
    {
        return;
    }

    currentSkyLayer = desiredSkyLayer;

    const float lowerHeight =
        16.f
        + 32.f
        * std::max(0, desiredSkyLayer - CEILINGLAYER);

    const float upperHeight =
        lowerHeight + 1.f;

    auto& positions =
        skyMesh.data[
            static_cast<int>(Mesh::BufferType::Position)
        ];

    // The sky mesh contains 12 vertices.
    // Vertices 0-5 are the fully opaque upper plane.
    for (int vertex = 0; vertex < 6; ++vertex)
    {
        positions[vertex * 3 + 1] = upperHeight;
    }

    // Vertices 6-11 are the half-transparent lower plane.
    for (int vertex = 6; vertex < 12; ++vertex)
    {
        positions[vertex * 3 + 1] = lowerHeight;
    }

    // Mesh::init() exits early when the mesh is already initialized,
    // so destroy the old OpenGL buffers before uploading the new positions.
    if (skyMesh.isInitialized())
    {
        skyMesh.destroy();
        skyMesh.init();
    }
}
#ifndef EDITOR
static ConsoleVariable<bool> cvar_allowChunkRebuild("/allow_chunk_rebuild", true);
#endif

void glDrawWorld(view_t* camera, int mode)
{
    const PlayableFloorId renderFloor = getCameraPlayableFloor(camera);
#ifndef EDITOR
    // Mirage overlays never mutate map.tiles. Rebuild only this floor's
    // visual cache when its bounded overlay registry changes.
    const std::uint64_t illusionRevision = IllusionMagic::visualRevision();
    auto existingCache = chunksByPlayableFloor.find(renderFloor);
    if (existingCache != chunksByPlayableFloor.end()
        && existingCache->second.illusionVisualRevision != illusionRevision)
    {
        chunksByPlayableFloor.erase(renderFloor);
    }
#endif
    auto cacheEntry = chunksByPlayableFloor.find(renderFloor);
    if (cacheEntry == chunksByPlayableFloor.end()
        || cacheEntry->second.chunks.empty())
    {
        createChunks(renderFloor);
        cacheEntry = chunksByPlayableFloor.find(renderFloor);
    }
    if (cacheEntry == chunksByPlayableFloor.end()
        || cacheEntry->second.chunks.empty())
    {
        return;
    }
    auto& chunks = cacheEntry->second.chunks;
    const Sint32* renderFloorTiles =
        map.tilesForPlayableFloorRendering(renderFloor);
#ifndef EDITOR
    static ConsoleVariable<bool> cvar_skipDrawWorld("/skipdrawworld", false);
    if (*cvar_skipDrawWorld) {
        return;
    }
#endif
   
    // select texture atlas
    constexpr int numTileAtlases = sizeof(AnimatedTile::indices) / sizeof(AnimatedTile::indices[0]);
    const int atlasIndex = (ticks % (numTileAtlases * 10)) / 10;
    GL_CHECK_ERR(glActiveTexture(GL_TEXTURE2));
    bindTextureAtlas(atlasIndex);
    GL_CHECK_ERR(glActiveTexture(GL_TEXTURE0));
    if ( mode == REALCOLORS )
    {
        bindRendererVisibilityMap(
            *camera,
            map
        );
    }
    const Uint32* rendererVisibleLayers = rendererVisibilityLayers(*camera);
    // upload uniforms for dither shader
    if (mode == REALCOLORS) {
        worldDitheredShader.bind();
        const GLfloat light[4] = { (float)getLightAtModifier, (float)getLightAtModifier, (float)getLightAtModifier, 1.f };
        GL_CHECK_ERR(glUniform4fv(worldDitheredShader.uniform("uLightFactor"), 1, light));
    }
    
    // bind core shader
    auto& shader = mode == REALCOLORS ?
        worldShader : worldDarkShader;
    shader.bind();
    
    // upload uniforms for core shader
    if (&shader != &worldDarkShader) {
        const GLfloat light[4] = { (float)getLightAtModifier, (float)getLightAtModifier, (float)getLightAtModifier, 1.f };
        GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightFactor"), 1, light));
        const float cameraPos[4] = {(float)camera->x * 32.f, -(float)camera->z, (float)camera->y * 32.f, 1.f};
        GL_CHECK_ERR(glUniform4fv(shader.uniform("uCameraPos"), 1, cameraPos));
    }
    
    const bool ditheringDisabled = ticks - ditherDisabledTime < TICKS_PER_SECOND;
    
    // update chunk dithering & mark chunks for rebuilding
    static thread_local std::vector<std::pair<int, Chunk*>> chunksToBuild;
    static thread_local std::vector<Uint32> chunkBuildMarks;
    static thread_local Uint32 chunkBuildGeneration = 0;
    chunksToBuild.clear();
    if (chunksToBuild.capacity() < chunks.size())
    {
        chunksToBuild.reserve(chunks.size());
    }
    if ( chunkBuildMarks.size() < chunks.size() )
    {
        chunkBuildMarks.resize(chunks.size(), 0);
    }
    ++chunkBuildGeneration;
    if ( chunkBuildGeneration == 0 )
    {
        std::fill(chunkBuildMarks.begin(), chunkBuildMarks.end(), 0);
        chunkBuildGeneration = 1;
    }
    for (int index = 0; index < chunks.size(); ++index) {
        auto& chunk = chunks[index];
        auto& dither = chunk.dithering[camera];
        if (ticks != dither.lastUpdateTick) {
            dither.lastUpdateTick = ticks;
            for (int x = chunk.x; x < chunk.x + chunk.w; ++x) {
                for (int y = chunk.y; y < chunk.y + chunk.h; ++y) {
                    if (
                            camera->vismap[
                                y + x * map.height
                            ]
                            || rendererColumnHasVisibleGeometry(
                                rendererVisibleLayers,
                                map,
                                renderFloorTiles,
                                x,
                                y
                            )
                        )
                        {
                        if (ditheringDisabled) {
                            dither.value = Chunk::Dither::MAX;
                        } else {
                            dither.value = std::min(Chunk::Dither::MAX, dither.value + 2);
                        }
                        goto end;
                    }
                }
            }
            if (ditheringDisabled) {
                dither.value = 0;
            } else {
                dither.value = std::max(0, dither.value - 2);
            }
        end:;
        }
        if (dither.value) {
            if (chunk.isDirty(map)) {
                chunkBuildMarks[index] = chunkBuildGeneration;
                chunksToBuild.emplace_back(index, &chunk);
            }
        }
    }
    
    // mark chunk neighbors for building (in-case of shared walls)
    const int dim = 4; // size of chunk in tiles
    const int yoff = 1;
    const int xoff = (map.height / dim) + ((map.height % dim) ? 1 : 0);
    for (size_t it = 0; it < chunksToBuild.size();) {
        const int index = chunksToBuild[it].first;
        bool foundDirtyNeighbor = false; // call the police
        for (int x = -xoff; x <= xoff; x += xoff) {
            for (int y = -yoff; y <= yoff; y += yoff) {
                if ((x && y) || (!x && !y)) {
                    continue;
                }
                const int off = index + x + y;
                if (off < 0 || off >= chunks.size()) {
                    continue;
                }
                auto& neighbor = chunks[off];
                if (chunkBuildMarks[off] != chunkBuildGeneration) {
                    chunkBuildMarks[off] = chunkBuildGeneration;
                    chunksToBuild.emplace_back(off, &neighbor);
                    if (neighbor.isDirty(map)) {
                        // if this neighbor chunk needs rebuilding,
                        // it's possible _its_ neighbors need rebuilding too.
                        // therefore, restart the search for adjacent chunks.
                        it = 0;
                        foundDirtyNeighbor = true;
                    }
                }
            }
        }
        if (!foundDirtyNeighbor) {
            ++it;
        }
    }
    if (chunksToBuild.size() > 1)
    {
        std::sort(chunksToBuild.begin(), chunksToBuild.end(),
            [](const auto& lhs, const auto& rhs) {
                return lhs.first < rhs.first;
            });
    }
    
#ifdef EDITOR
    constexpr bool allowChunkRebuild = true;
#else
    const bool allowChunkRebuild = *cvar_allowChunkRebuild;
#endif
    
    // determine whether we should draw clouds, and their texture
    int cloudtile;
    const bool clouds = shouldDrawClouds(map, &cloudtile, false);
    // Recalculate the plane on the first skybox draw.
    // Later editor changes are handled when map chunks are rebuilt.
    if (clouds && currentSkyLayer < 0)
    {
        updateDynamicSkyHeight(map, renderFloor);
    }
                // build chunks
                if (allowChunkRebuild)
            {
                if (chunksToBuild.size() > 0)
                {
                    bool rebuildClouds = shouldDrawClouds(map);

                    if (rebuildClouds)
                    {
                        updateDynamicSkyHeight(map, renderFloor);
                    }

                    for (auto& pair : chunksToBuild)
                    {
                        auto& chunk = *pair.second;
                        chunk.build(
                            map,
                            shouldGenerateFallbackCeiling(rebuildClouds),
                            chunk.x,
                            chunk.y,
                            chunk.w,
                            chunk.h,
                            renderFloor
                        );
                    }
                }
            }
    
    // draw chunks
    for (auto& chunk : chunks) {
        auto& dither = chunk.dithering[camera];
        if (dither.value) {
            if (mode == REALCOLORS) {
                if (dither.value == 10) {
                    worldShader.bind();
                    chunk.draw();
                } else {
                    worldDitheredShader.bind();
                    GL_CHECK_ERR(glUniform1f(worldDitheredShader.uniform("uDitherAmount"),
                        (float)((uint32_t)1 << (dither.value - 1)) / (1 << (Chunk::Dither::MAX / 2 - 1))));
                    chunk.draw();
                }
            } else {
                chunk.draw();
            }
        }
    }
    
    // draw clouds
    // do this after drawing walls/floors/etc because that way most of it can
    // fail the depth test, improving fill rate.
    if (clouds && mode == REALCOLORS) {
        auto& shader = skyShader;
        shader.bind();
        GL_CHECK_ERR(glDepthMask(GL_FALSE));
        GL_CHECK_ERR(glEnable(GL_BLEND));
        
        // upload texture scroll value
        const float scroll[2] = {
            ((float)(ticks % 60) / 60.f),
            ((float)(ticks % 120) / 120.f),
        };
        GL_CHECK_ERR(glUniform2fv(shader.uniform("uScroll"), 1, scroll));
        
        // upload light value
        const float light[4] = {
            (float)getLightAtModifier,
            (float)getLightAtModifier,
            (float)getLightAtModifier,
            1.f,
        };
        GL_CHECK_ERR(glUniform4fv(shader.uniform("uLightFactor"), 1, light));
        
        // bind cloud texture
        GL_CHECK_ERR(glBindTexture(GL_TEXTURE_2D, texid[(long int)tiles[cloudtile]->userdata]));
        
        // draw sky
        skyMesh.draw();
        
        // reset GL
        GL_CHECK_ERR(glDisable(GL_BLEND));
        GL_CHECK_ERR(glDepthMask(GL_TRUE));
    }
}

static int dirty = 1;
static int oldx = 0, oldy = 0;
static unsigned int oldpix = 0;

unsigned int GO_GetPixelU32(int x, int y, view_t& camera)
{
    if (!dirty && (oldx==x) && (oldy==y)) {
        return oldpix;
    }
    
    if (!hdrEnabled) {
        main_framebuffer.unbindForWriting();
    }
    
#ifndef EDITOR
    float fogDistance = *cvar_fogDistance;
    *cvar_fogDistance = 0.f;
#endif
	if (dirty) {
        GL_CHECK_ERR(glClearColor(0.f, 0.f, 0.f, 0.f));
        GL_CHECK_ERR(glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT));
		glBeginCamera(&camera, false, map);
		glDrawWorld(&camera, ENTITYUIDS);
		drawEntities3D(&camera, ENTITYUIDS);
		glEndCamera(&camera, false, map);
	}
#ifndef EDITOR
    *cvar_fogDistance = fogDistance;
#endif

	GLubyte pixel[4];
    GL_CHECK_ERR(glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, (void*)pixel));
	oldpix = pixel[0] + (((Uint32)pixel[1]) << 8) + (((Uint32)pixel[2]) << 16) + (((Uint32)pixel[3]) << 24);
    if (!hdrEnabled) {
        main_framebuffer.bindForWriting();
    }
	dirty = 0;
	return oldpix;
}

const char* gl_error_string(GLenum err) {
    switch (err) {
    case GL_NO_ERROR:
        return "GL_NO_ERROR";
    case GL_INVALID_ENUM:
        assert(0 && "GL_INVALID_ENUM");
        return "GL_INVALID_ENUM";
    case GL_INVALID_VALUE:
        assert(0 && "GL_INVALID_VALUE");
        return "GL_INVALID_VALUE";
    case GL_INVALID_OPERATION:
        assert(0 && "GL_INVALID_OPERATION");
        return "GL_INVALID_OPERATION";
    case GL_STACK_OVERFLOW:
        assert(0 && "GL_STACK_OVERFLOW");
        return "GL_STACK_OVERFLOW";
    case GL_STACK_UNDERFLOW:
        assert(0 && "GL_STACK_UNDERFLOW");
        return "GL_STACK_UNDERFLOW";
    case GL_OUT_OF_MEMORY:
        assert(0 && "GL_OUT_OF_MEMORY");
        return "GL_OUT_OF_MEMORY";
    case GL_TABLE_TOO_LARGE:
        assert(0 && "GL_TABLE_TOO_LARGE");
        return "GL_TABLE_TOO_LARGE";
    case GL_INVALID_FRAMEBUFFER_OPERATION:
        assert(0 && "GL_INVALID_FRAMEBUFFER_OPERATION");
        return "GL_INVALID_FRAMEBUFFER_OPERATION";
    default:
        assert(0 && "unknown OpenGL error!");
        return nullptr;
    }
}

void GO_SwapBuffers(SDL_Window* screen)
{
	dirty = 1;
    
    if (!hdrEnabled) {
        main_framebuffer.unbindForWriting();
        main_framebuffer.bindForReading();
        GL_CHECK_ERR(glClearColor(0.f, 0.f, 0.f, 0.f));
        GL_CHECK_ERR(glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT));
        main_framebuffer.draw(vidgamma);
    }
	
	{
		AutomatiaPerformance::ScopedMeasurement measurement(
			AutomatiaPerformance::Metric::PRESENT_CALL);
		SDL_GL_SwapWindow(screen);
	}
	if (AutomatiaPerformance::collector().enabled())
	{
		const auto summary = AutomatiaPerformance::collector().recordPresentedFrame(
			AutomatiaPerformance::Collector::Clock::now());
		if (summary)
		{
			const std::string frameRecord = AutomatiaPerformance::serializeSummary(*summary);
			const std::string costRecord = AutomatiaPerformance::serializeCostSummary(*summary);
			if (frameRecord.size() < 900 && costRecord.size() < 900)
			{
				printlog("[AUTOMATIA PERF] %s", frameRecord.c_str());
				printlog("[AUTOMATIA PERF] %s", costRecord.c_str());
			}
			else
			{
				printlog("[AUTOMATIA PERF] SUMMARY_REJECTED reason=logger_record_budget_exceeded");
			}
		}
	}
    
#ifndef EDITOR
    // enable HDR if desired
    hdrEnabled = *MainMenu::cvar_hdrEnabled;
#endif
    
    if (!hdrEnabled) {
        main_framebuffer.bindForWriting();
    }
}

static float chunkTexCoords[3];
static inline void makeTexCoords(float x, float y, float tile) {
#define fdivf(A, B) A / B
    constexpr float dim = 32.f;
    chunkTexCoords[0] = floorf(fmodf(tile, dim) + x) / dim;
    chunkTexCoords[1] = floorf(fdivf(tile, dim) + y) / dim;
}

bool Chunk::build(const map_t& map, bool ceiling, int startX, int startY,
    int w, int h, PlayableFloorId playableFloor,
    const std::string& mapInstanceKey)
{
    Chunk candidate;
    if (!candidate.buildInPlace(map, ceiling, startX, startY, w, h,
            playableFloor, mapInstanceKey))
    {
        return false;
    }
    candidate.dithering.swap(dithering);
    destroyBuffers();
    *this = std::move(candidate);
    return true;
}

bool Chunk::buildInPlace(const map_t& map, bool ceiling,
    int startX, int startY, int w, int h,
    PlayableFloorId playableFloor, const std::string& mapInstanceKey) {
    try
    {
    // Chunk uploads are synchronous, so retain the temporary vertex storage
    // between rebuilds instead of allocating four buffers for every dirty
    // chunk.  thread_local keeps this safe if editor/render work ever moves
    // to a separate thread.
    static thread_local std::vector<float> positions;
    static thread_local std::vector<float> texcoords;
    static thread_local std::vector<float> colors;
    static thread_local std::vector<float> lightLayers;
    static thread_local std::vector<Uint8> solidTileStencil;
    positions.clear();
    texcoords.clear();
    colors.clear();
    lightLayers.clear();
    const Sint32* mapTiles = map.tilesForPlayableFloorRendering(playableFloor);
    this->playableFloor = playableFloor;
    dirtyCacheValid = false;
    
    positions.reserve(1200);
    texcoords.reserve(800);
    colors.reserve(1200);
    lightLayers.reserve(400);
    // determine ceiling texture
    int mapceilingtile = 50;
    if (map.flags[MAP_FLAG_CEILINGTILE] > 0 && map.flags[MAP_FLAG_CEILINGTILE] < numtiles) {
        mapceilingtile = map.flags[MAP_FLAG_CEILINGTILE];
    }
    
    int index2 = 0;
    const int endX = std::min((int)map.width, startX + w);
    const int endY = std::min((int)map.height, startY + h);
    
    // copy tiles
    this->x = startX;
    this->y = startY;
    this->w = endX - startX;
    this->h = endY - startY;
    const int sizeOfTiles = this->w * this->h * MAPLAYERS;
    this->tiles.clear();
    this->tiles.resize(sizeOfTiles);
    if (!mapTiles)
    {
        std::fill(this->tiles.begin(), this->tiles.end(), 0);
        indices = 0;
        if (!buildBuffers(positions, texcoords, colors, lightLayers))
        {
            indices = 0;
            tiles.clear();
            destroyBuffers();
            return false;
        }
        return true;
    }

    const auto readTileVisuallySolid = [&](const int tileX, const int tileY,
        const int tileZ) -> bool
    {
        if (tileX < 0 || tileY < 0 || tileZ < 0
            || tileX >= map.width || tileY >= map.height
            || tileZ >= MAPLAYERS)
        {
            return false;
        }
        const int tileIndex = tileZ + tileY * MAPLAYERS
            + tileX * map.height * MAPLAYERS;
        if (mapTiles[tileIndex] == 0
            || mapTiles[tileIndex] == TRANSPARENT_TILE)
        {
            return false;
        }
#ifndef EDITOR
        if ((tileZ == FLOORLAYER
                && (mapInstanceKey.empty()
                    ? IllusionMagic::hidesFloorAt(
                        playableFloor, tileX, tileY)
                    : IllusionMagic::hidesFloorAtForInstance(
                        mapInstanceKey, playableFloor, tileX, tileY)))
            || (tileZ == OBSTACLELAYER
                && (mapInstanceKey.empty()
                    ? IllusionMagic::hidesWallAt(
                        playableFloor, tileX, tileY)
                    : IllusionMagic::hidesWallAtForInstance(
                        mapInstanceKey, playableFloor, tileX, tileY))))
        {
            return false;
        }
#endif
        return true;
    };

    // Face generation asks about each tile's four neighbors repeatedly. Cache
    // solidity for the chunk plus a one-tile border so those repeated queries
    // perform no duplicate bounds, tile, or illusion-overlay work.
    const int solidStencilStartX = startX - 1;
    const int solidStencilStartY = startY - 1;
    const int solidStencilWidth = this->w + 2;
    const int solidStencilHeight = this->h + 2;
    solidTileStencil.resize(
        static_cast<std::size_t>(solidStencilWidth)
        * static_cast<std::size_t>(solidStencilHeight)
        * MAPLAYERS);
    for ( int tileX = solidStencilStartX;
        tileX < solidStencilStartX + solidStencilWidth;
        ++tileX )
    {
        for ( int tileY = solidStencilStartY;
            tileY < solidStencilStartY + solidStencilHeight;
            ++tileY )
        {
            const std::size_t stencilBase =
                (static_cast<std::size_t>(tileX - solidStencilStartX)
                    * static_cast<std::size_t>(solidStencilHeight)
                    + static_cast<std::size_t>(tileY - solidStencilStartY))
                * MAPLAYERS;
            for ( int tileZ = 0; tileZ < MAPLAYERS; ++tileZ )
            {
                solidTileStencil[stencilBase + tileZ] =
                    readTileVisuallySolid(tileX, tileY, tileZ) ? 1 : 0;
            }
        }
    }
    const auto tileVisuallySolid = [&](const int tileX, const int tileY,
        const int tileZ) -> bool
    {
        if ( tileX < solidStencilStartX
            || tileY < solidStencilStartY
            || tileX >= solidStencilStartX + solidStencilWidth
            || tileY >= solidStencilStartY + solidStencilHeight
            || tileZ < 0 || tileZ >= MAPLAYERS )
        {
            return false;
        }
        const std::size_t stencilIndex =
            (static_cast<std::size_t>(tileX - solidStencilStartX)
                * static_cast<std::size_t>(solidStencilHeight)
                + static_cast<std::size_t>(tileY - solidStencilStartY))
            * MAPLAYERS + static_cast<std::size_t>(tileZ);
        return solidTileStencil[stencilIndex] != 0;
    };
    
    for (int x = startX; x < endX; ++x) {
        for (int y = startY; y < endY; ++y) {

            bool hasUpperStructure = false;
			const int tileColumnBase = y * MAPLAYERS + x * map.height * MAPLAYERS;

			if ( ceiling )
			{
				for (int checkZ = FIRST_EXTRA_LAYER;
					checkZ < MAPLAYERS;
					++checkZ)
				{
					const int checkIndex = tileColumnBase + checkZ;

					if (mapTiles[checkIndex] != 0
						&& mapTiles[checkIndex] != TRANSPARENT_TILE)
					{
						hasUpperStructure = true;
						break;
					}
				}
            }

            for (int z = 0; z < MAPLAYERS; ++z) {
                const size_t firstPositionForLayer = positions.size();
                const int index = tileColumnBase + z;
                const bool validMapLayer = z >= 0 && z < MAPLAYERS;

                const bool generatedCeiling =
                ceiling
                && z == FIRST_EXTRA_LAYER
                && !hasUpperStructure;

                const bool solidMapTile = validMapLayer
                    && tileVisuallySolid(x, y, z);
                // build walls
                if (validMapLayer)
                {
                    assert(index2 < sizeOfTiles);
					const Sint32 tileValue = mapTiles[index];
					this->tiles[index2] = tileValue;
                    ++index2;

                    if (solidMapTile)
                    {
                    // select texture
                    float tile = mapceilingtile;
                    if (tileValue >= 0 && tileValue < numtiles) {
                        if (tileValue >= 22 && tileValue < 30) {
                            // water special case
                            tile = 267 + tileValue - 22;
                        }
                        else if (tileValue >= 64 && tileValue < 72) {
                            // lava special case
                            tile = 285 + tileValue - 64;
                        }
                        else {
                            tile = tileValue;
                        }
                    }
                    
                    // determine lava texture
                    bool lavaTexture = false;
                    if ((tile >= 64 && tile < 72) ||
                        (tile >= 129 && tile < 135) ||
                        (tile >= 136 && tile < 139) ||
                        (tile >= 285 && tile < 293) ||
                        (tile >= 294 && tile < 302)) {
                        lavaTexture = true;
                    }

                    // draw east wall
                    if (!tileVisuallySolid(x + 1, y, z)) {
                        if (z) { // normal wall
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, z * 32.f - 16.f, y * 32.f + 32.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, z * 32.f - 48.f, y * 32.f + 32.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, z * 32.f - 48.f, y * 32.f + 0.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, z * 32.f - 16.f, y * 32.f + 32.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, z * 32.f - 48.f, y * 32.f + 0.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, z * 32.f - 16.f, y * 32.f + 0.f});
                        }
                        else { // darkened pit
                            for (int j = z - 1; j <= z; ++j) {
                                colors.insert(colors.end(), {1.f, 1.f, 1.f});
                                makeTexCoords(0.f, 0.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 32.f, j * 32.f - 16.f, y * 32.f + 32.f});
                                
                                if (j == z - 1) { colors.insert(colors.end(), {0.f, 0.f, 0.f}); }
                                else { colors.insert(colors.end(), {1.f, 1.f, 1.f}); }
                                makeTexCoords(0.f, 1.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 32.f, j * 32.f - 48.f, y * 32.f + 32.f});
                                
                                if (j == z - 1) { colors.insert(colors.end(), {0.f, 0.f, 0.f}); }
                                else { colors.insert(colors.end(), {1.f, 1.f, 1.f}); }
                                makeTexCoords(1.f, 1.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 32.f, j * 32.f - 48.f, y * 32.f + 0.f});
                                
                                colors.insert(colors.end(), {1.f, 1.f, 1.f});
                                makeTexCoords(0.f, 0.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 32.f, j * 32.f - 16.f, y * 32.f + 32.f});
                                
                                if (j == z - 1) { colors.insert(colors.end(), {0.f, 0.f, 0.f}); }
                                else { colors.insert(colors.end(), {1.f, 1.f, 1.f}); }
                                makeTexCoords(1.f, 1.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 32.f, j * 32.f - 48.f, y * 32.f + 0.f});
                                
                                colors.insert(colors.end(), {1.f, 1.f, 1.f});
                                makeTexCoords(1.f, 0.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 32.f, j * 32.f - 16.f, y * 32.f + 0.f});
                            }
                        }
                    }

                    // draw south wall
                    if (!tileVisuallySolid(x, y + 1, z)) {
                        if (z) { // normal wall
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, z * 32.f - 16.f, y * 32.f + 32.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, z * 32.f - 48.f, y * 32.f + 32.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, z * 32.f - 48.f, y * 32.f + 32.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, z * 32.f - 16.f, y * 32.f + 32.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, z * 32.f - 48.f, y * 32.f + 32.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, z * 32.f - 16.f, y * 32.f + 32.f});
                        }
                        else { // darkened pit
                            for (int j = z - 1; j <= z; ++j) {
                                colors.insert(colors.end(), {1.f, 1.f, 1.f});
                                makeTexCoords(0.f, 0.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 0.f, j * 32.f - 16.f, y * 32.f + 32.f});
                                
                                if (j == z - 1) { colors.insert(colors.end(), {0.f, 0.f, 0.f}); }
                                else { colors.insert(colors.end(), {1.f, 1.f, 1.f}); }
                                makeTexCoords(0.f, 1.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 0.f, j * 32.f - 48.f, y * 32.f + 32.f});
                                
                                if (j == z - 1) { colors.insert(colors.end(), {0.f, 0.f, 0.f}); }
                                else { colors.insert(colors.end(), {1.f, 1.f, 1.f}); }
                                makeTexCoords(1.f, 1.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 32.f, j * 32.f - 48.f, y * 32.f + 32.f});
                                
                                colors.insert(colors.end(), {1.f, 1.f, 1.f});
                                makeTexCoords(0.f, 0.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 0.f, j * 32.f - 16.f, y * 32.f + 32.f});
                                
                                if (j == z - 1) { colors.insert(colors.end(), {0.f, 0.f, 0.f}); }
                                else { colors.insert(colors.end(), {1.f, 1.f, 1.f}); }
                                makeTexCoords(1.f, 1.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 32.f, j * 32.f - 48.f, y * 32.f + 32.f});
                                
                                colors.insert(colors.end(), {1.f, 1.f, 1.f});
                                makeTexCoords(1.f, 0.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 32.f, j * 32.f - 16.f, y * 32.f + 32.f});
                            }
                        }
                    }

                    // draw west wall
                    if (!tileVisuallySolid(x - 1, y, z)) {
                        if (z) { // normal wall
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, z * 32.f - 16.f, y * 32.f + 0.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, z * 32.f - 48.f, y * 32.f + 0.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, z * 32.f - 48.f, y * 32.f + 32.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, z * 32.f - 16.f, y * 32.f + 0.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, z * 32.f - 48.f, y * 32.f + 32.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, z * 32.f - 16.f, y * 32.f + 32.f});
                        }
                        else { // darkened pit
                            for (int j = z - 1; j <= z; ++j) {
                                colors.insert(colors.end(), {1.f, 1.f, 1.f});
                                makeTexCoords(0.f, 0.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 0.f, j * 32.f - 16.f, y * 32.f + 0.f});
                                
                                if (j == z - 1) { colors.insert(colors.end(), {0.f, 0.f, 0.f}); }
                                else { colors.insert(colors.end(), {1.f, 1.f, 1.f}); }
                                makeTexCoords(0.f, 1.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 0.f, j * 32.f - 48.f, y * 32.f + 0.f});
                                
                                if (j == z - 1) { colors.insert(colors.end(), {0.f, 0.f, 0.f}); }
                                else { colors.insert(colors.end(), {1.f, 1.f, 1.f}); }
                                makeTexCoords(1.f, 1.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 0.f, j * 32.f - 48.f, y * 32.f + 32.f});
                                
                                colors.insert(colors.end(), {1.f, 1.f, 1.f});
                                makeTexCoords(0.f, 0.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 0.f, j * 32.f - 16.f, y * 32.f + 0.f});
                                
                                if (j == z - 1) { colors.insert(colors.end(), {0.f, 0.f, 0.f}); }
                                else { colors.insert(colors.end(), {1.f, 1.f, 1.f}); }
                                makeTexCoords(1.f, 1.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 0.f, j * 32.f - 48.f, y * 32.f + 32.f});
                                
                                colors.insert(colors.end(), {1.f, 1.f, 1.f});
                                makeTexCoords(1.f, 0.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 0.f, j * 32.f - 16.f, y * 32.f + 32.f});
                            }
                        }
                    }

                    // draw north wall
                    if (!tileVisuallySolid(x, y - 1, z)) {
                        if (z) { // normal wall
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, z * 32.f - 16.f, y * 32.f + 0.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, z * 32.f - 48.f, y * 32.f + 0.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, z * 32.f - 48.f, y * 32.f + 0.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, z * 32.f - 16.f, y * 32.f + 0.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, z * 32.f - 48.f, y * 32.f + 0.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, z * 32.f - 16.f, y * 32.f + 0.f});
                        }
                        else { // darkened pit
                            for (int j = z - 1; j <= z; ++j) {
                                colors.insert(colors.end(), {1.f, 1.f, 1.f});
                                makeTexCoords(0.f, 0.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 32.f, j * 32.f - 16.f, y * 32.f + 0.f});
                                
                                if (j == z - 1) { colors.insert(colors.end(), {0.f, 0.f, 0.f}); }
                                else { colors.insert(colors.end(), {1.f, 1.f, 1.f}); }
                                makeTexCoords(0.f, 1.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 32.f, j * 32.f - 48.f, y * 32.f + 0.f});
                                
                                if (j == z - 1) { colors.insert(colors.end(), {0.f, 0.f, 0.f}); }
                                else { colors.insert(colors.end(), {1.f, 1.f, 1.f}); }
                                makeTexCoords(1.f, 1.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 0.f, j * 32.f - 48.f, y * 32.f + 0.f});
                                
                                colors.insert(colors.end(), {1.f, 1.f, 1.f});
                                makeTexCoords(0.f, 0.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 32.f, j * 32.f - 16.f, y * 32.f + 0.f});
                                
                                if (j == z - 1) { colors.insert(colors.end(), {0.f, 0.f, 0.f}); }
                                else { colors.insert(colors.end(), {1.f, 1.f, 1.f}); }
                                makeTexCoords(1.f, 1.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 0.f, j * 32.f - 48.f, y * 32.f + 0.f});
                                
                                colors.insert(colors.end(), {1.f, 1.f, 1.f});
                                makeTexCoords(1.f, 0.f, tile);
                                texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                                positions.insert(positions.end(), {x * 32.f + 0.f, j * 32.f - 16.f, y * 32.f + 0.f});
                            }
                        }
                    }
                }
            }    
                // build floor and ceiling
                {
                    // select floor/ceiling texture
                    float tile = mapceilingtile;

                    // A generated ceiling must use the map's configured ceiling texture.
                    // Only real tile surfaces should take their texture from mapTiles[index].
                    if (!generatedCeiling && validMapLayer)
                    {
                        if (mapTiles[index] < 0 || mapTiles[index] >= numtiles)
                        {
                            tile = 0;
                        }
                        else
                        {
                            tile = mapTiles[index];
                        }
                    }
                    
                    // determine lava texture
                    bool lavaTexture = false;
                    if ((tile >= 64 && tile < 72) ||
                        (tile >= 129 && tile < 135) ||
                        (tile >= 136 && tile < 139) ||
                        (tile >= 285 && tile < 293) ||
                        (tile >= 294 && tile < 302)) {
                        lavaTexture = true;
                    }
                    
                    // build floor
                    if (z < OBSTACLELAYER && solidMapTile) {
                        if (!tileVisuallySolid(x, y, z + 1)) {
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, -16.f - 32.f * abs(z), y * 32.f + 0.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, -16.f - 32.f * abs(z), y * 32.f + 32.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, -16.f - 32.f * abs(z), y * 32.f + 32.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, -16.f - 32.f * abs(z), y * 32.f + 0.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, -16.f - 32.f * abs(z), y * 32.f + 32.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, -16.f - 32.f * abs(z), y * 32.f + 0.f});
                        }
                    }
                    
                    /*
                     * Z3.3D: every authored solid layer can become the walking
                     * surface of the next playable floor. Legacy Barony only
                     * emitted a top face for layer 0, which leaves layer-1+
                     * platforms visually open/black when viewed from above.
                     * Emit the exposed top cap of every solid structural tile.
                     */
                    if ( z >= OBSTACLELAYER && solidMapTile )
                    {
                        const bool topExposed =
                            !tileVisuallySolid(x, y, z + 1);
                        if ( topExposed )
                        {
                            const float topHeight = z * 32.f - 16.f;
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, topHeight, y * 32.f + 0.f});

                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, topHeight, y * 32.f + 32.f});

                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, topHeight, y * 32.f + 32.f});

                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, topHeight, y * 32.f + 0.f});

                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, topHeight, y * 32.f + 32.f});

                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, topHeight, y * 32.f + 0.f});
                        }
                    }

                    // build underside/ceiling of an upper structural tile
                    if (z > OBSTACLELAYER && (solidMapTile || generatedCeiling)) {
                            bool drawCeilingSurface = false;

                            if (generatedCeiling)
                            {
                                drawCeilingSurface = true;
                            }
                            else if (solidMapTile && z > OBSTACLELAYER)
                            {
				drawCeilingSurface =
                                    !tileVisuallySolid(x, y, z - 1);
                            }
                            if (drawCeilingSurface) {
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, 16.f + 32.f * abs(z - 2), y * 32.f + 0.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, 16.f + 32.f * abs(z - 2), y * 32.f + 0.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, 16.f + 32.f * abs(z - 2), y * 32.f + 32.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 0.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, 16.f + 32.f * abs(z - 2), y * 32.f + 0.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(1.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 32.f, 16.f + 32.f * abs(z - 2), y * 32.f + 32.f});
                            
                            colors.insert(colors.end(), {1.f, 1.f, 1.f});
                            makeTexCoords(0.f, 1.f, tile);
                            texcoords.insert(texcoords.end(), &chunkTexCoords[0], &chunkTexCoords[2]);
                            positions.insert(positions.end(), {x * 32.f + 0.f, 16.f + 32.f * abs(z - 2), y * 32.f + 32.f});
                        }
                    }
            }
            const size_t vertexCountAfterLayer =
	positions.size();

const size_t verticesAdded =
	(vertexCountAfterLayer - firstPositionForLayer) / 3;

lightLayers.insert(
	lightLayers.end(),
	verticesAdded,
	static_cast<float>(z)
);
            }
        }
    }
const size_t vertexCount =
	positions.size() / 3;

assert(texcoords.size() / 2 == vertexCount);
assert(colors.size() / 3 == vertexCount);
assert(lightLayers.size() == vertexCount);

indices =
	static_cast<int>(vertexCount);

if (!buildBuffers(
	positions,
	texcoords,
	colors,
	lightLayers
))
{
    indices = 0;
    tiles.clear();
    destroyBuffers();
    return false;
}
return true;
    }
    catch (...)
    {
        indices = 0;
        tiles.clear();
        destroyBuffers();
        return false;
    }
}

namespace
{
bool checkChunkGlErrors(const char* operation) noexcept
{
	bool success = true;
	GLenum error = GL_NO_ERROR;
	while ((error = glGetError()) != GL_NO_ERROR)
	{
		success = false;
		printlog(
			"[OpenGL]: chunk preparation failed after %s, type = 0x%x, message = %s",
			operation,
			error,
			gl_error_string(error));
	}
	return success;
}

class ChunkGlStateGuard
{
public:
	ChunkGlStateGuard() noexcept
	{
		if (!checkChunkGlErrors("pre-existing renderer state"))
		{
			return;
		}
#ifdef VERTEX_ARRAYS_ENABLED
		glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVertexArray);
		if (!checkChunkGlErrors("querying the current vertex array"))
		{
			return;
		}
#endif
		glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previousArrayBuffer);
		ready = checkChunkGlErrors("querying the current array buffer");
	}

	ChunkGlStateGuard(const ChunkGlStateGuard&) = delete;
	ChunkGlStateGuard& operator=(const ChunkGlStateGuard&) = delete;

	~ChunkGlStateGuard() noexcept
	{
		(void)restore();
	}

	bool restore() noexcept
	{
		if (!ready)
		{
			return false;
		}
		bool success = true;
#ifdef VERTEX_ARRAYS_ENABLED
		glBindVertexArray(static_cast<GLuint>(previousVertexArray));
		success = checkChunkGlErrors(
			"restoring the vertex-array binding") && success;
#endif
		glBindBuffer(GL_ARRAY_BUFFER,
			static_cast<GLuint>(previousArrayBuffer));
		success = checkChunkGlErrors(
			"restoring the array-buffer binding") && success;
		ready = false;
		return success;
	}

	bool isReady() const noexcept { return ready; }

private:
	GLint previousVertexArray = 0;
	GLint previousArrayBuffer = 0;
	bool ready = false;
};
}

bool Chunk::buildBuffers(
	const std::vector<float>& positions,
	const std::vector<float>& texcoords,
	const std::vector<float>& colors,
	const std::vector<float>& lightLayers)
{
	const std::size_t vertexCount = positions.size() / 3;
	if (positions.size() % 3 != 0
		|| texcoords.size() / 2 != vertexCount
		|| texcoords.size() % 2 != 0
		|| colors.size() / 3 != vertexCount
		|| colors.size() % 3 != 0
		|| lightLayers.size() != vertexCount
		|| positions.size() > static_cast<std::size_t>(
			std::numeric_limits<GLsizeiptr>::max()) / sizeof(float)
		|| texcoords.size() > static_cast<std::size_t>(
			std::numeric_limits<GLsizeiptr>::max()) / sizeof(float)
		|| colors.size() > static_cast<std::size_t>(
			std::numeric_limits<GLsizeiptr>::max()) / sizeof(float)
		|| lightLayers.size() > static_cast<std::size_t>(
			std::numeric_limits<GLsizeiptr>::max()) / sizeof(float)
		|| positions.size() > static_cast<std::size_t>(
			std::numeric_limits<GLint>::max()) / sizeof(float)
		|| texcoords.size() > static_cast<std::size_t>(
			std::numeric_limits<GLint>::max()) / sizeof(float)
		|| colors.size() > static_cast<std::size_t>(
			std::numeric_limits<GLint>::max()) / sizeof(float)
		|| lightLayers.size() > static_cast<std::size_t>(
			std::numeric_limits<GLint>::max()) / sizeof(float))
	{
		return false;
	}

	ChunkGlStateGuard stateGuard;
	if (!stateGuard.isReady())
	{
		return false;
	}
	auto checked = [](const char* operation, const auto& call) noexcept
	{
		call();
		return checkChunkGlErrors(operation);
	};

#ifdef VERTEX_ARRAYS_ENABLED
	if (!vao
		&& (!checked("creating the candidate vertex array",
			[&]() { glGenVertexArrays(1, &vao); }) || !vao))
	{
		return false;
	}
	if (!checked("binding the candidate vertex array",
		[&]() { glBindVertexArray(vao); }))
	{
		return false;
	}
#endif
	auto ensureBuffer = [&](GLuint& buffer, const char* operation)
	{
		return buffer || (checked(operation, [&]() { glGenBuffers(1, &buffer); })
			&& buffer != 0);
	};
	if (!ensureBuffer(vbo_positions, "creating the position buffer")
		|| !ensureBuffer(vbo_texcoords, "creating the texture-coordinate buffer")
		|| !ensureBuffer(vbo_colors, "creating the color buffer")
		|| !ensureBuffer(vbo_lightlayers, "creating the light-layer buffer"))
	{
		return false;
	}
	auto upload = [&](GLuint buffer, const std::vector<float>& data,
		const char* operation)
	{
		if (!checked("binding a candidate vertex buffer",
			[&]() { glBindBuffer(GL_ARRAY_BUFFER, buffer); })
			|| !checked(operation, [&]()
			{
				glBufferData(GL_ARRAY_BUFFER,
					static_cast<GLsizeiptr>(data.size() * sizeof(float)),
					data.empty() ? nullptr : data.data(), GL_DYNAMIC_DRAW);
			}))
		{
			return false;
		}
		GLint allocatedBytes = -1;
		if (!checked("checking the allocated vertex-buffer size",
			[&]() { glGetBufferParameteriv(GL_ARRAY_BUFFER,
				GL_BUFFER_SIZE, &allocatedBytes); }))
		{
			return false;
		}
		return allocatedBytes == static_cast<GLint>(
			data.size() * sizeof(float));
	};

	if (!upload(vbo_positions, positions, "uploading candidate positions"))
	{
		return false;
	}
#ifdef VERTEX_ARRAYS_ENABLED
	if (!checked("configuring candidate position attributes",
		[&]() { glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr); })
		|| !checked("enabling candidate position attributes",
			[&]() { glEnableVertexAttribArray(0); }))
	{
		return false;
	}
#endif
	if (!upload(vbo_texcoords, texcoords, "uploading candidate texture coordinates"))
	{
		return false;
	}
#ifdef VERTEX_ARRAYS_ENABLED
	if (!checked("configuring candidate texture-coordinate attributes",
		[&]() { glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, nullptr); })
		|| !checked("enabling candidate texture-coordinate attributes",
			[&]() { glEnableVertexAttribArray(1); }))
	{
		return false;
	}
#endif
	if (!upload(vbo_colors, colors, "uploading candidate colors"))
	{
		return false;
	}
#ifdef VERTEX_ARRAYS_ENABLED
	if (!checked("configuring candidate color attributes",
		[&]() { glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 0, nullptr); })
		|| !checked("enabling candidate color attributes",
			[&]() { glEnableVertexAttribArray(2); }))
	{
		return false;
	}
#endif
	if (!upload(vbo_lightlayers, lightLayers,
		"uploading candidate light layers"))
	{
		return false;
	}
#ifdef VERTEX_ARRAYS_ENABLED
	if (!checked("configuring candidate light-layer attributes",
		[&]() { glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, 0, nullptr); })
		|| !checked("enabling candidate light-layer attributes",
			[&]() { glEnableVertexAttribArray(3); }))
	{
		return false;
	}
#else
	if (!checked("unbinding the candidate array buffer",
		[&]() { glBindBuffer(GL_ARRAY_BUFFER, 0); }))
	{
		return false;
	}
#endif
	return stateGuard.restore();
}

void Chunk::destroyBuffers() {
    if (vao) {
        GL_CHECK_ERR(glDeleteVertexArrays(1, &vao));
        vao = 0;
    }
    if (vbo_positions) {
        GL_CHECK_ERR(glDeleteBuffers(1, &vbo_positions));
        vbo_positions = 0;
    }
    if (vbo_texcoords) {
        GL_CHECK_ERR(glDeleteBuffers(1, &vbo_texcoords));
        vbo_texcoords = 0;
    }
    if (vbo_colors) {
        GL_CHECK_ERR(glDeleteBuffers(1, &vbo_colors));
        vbo_colors = 0;
    }
    if (vbo_lightlayers) {
	GL_CHECK_ERR(
		glDeleteBuffers(
                1,
                &vbo_lightlayers
            )
        );

        vbo_lightlayers = 0;
    }
    indices = 0;
}

void Chunk::draw() {
    if (!indices) {
        return;
    }
    
#ifdef VERTEX_ARRAYS_ENABLED
    GL_CHECK_ERR(glBindVertexArray(vao));
#else
    GL_CHECK_ERR(glBindBuffer(GL_ARRAY_BUFFER, vbo_positions));
    GL_CHECK_ERR(glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr));
    GL_CHECK_ERR(glEnableVertexAttribArray(0));
    
    GL_CHECK_ERR(glBindBuffer(GL_ARRAY_BUFFER, vbo_texcoords));
    GL_CHECK_ERR(glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, nullptr));
    GL_CHECK_ERR(glEnableVertexAttribArray(1));
    
    GL_CHECK_ERR(glBindBuffer(GL_ARRAY_BUFFER, vbo_colors));
    GL_CHECK_ERR(glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 0, nullptr));
    GL_CHECK_ERR(glEnableVertexAttribArray(2));
    GL_CHECK_ERR(
	glBindBuffer(
		GL_ARRAY_BUFFER,
		vbo_lightlayers
	)
);

GL_CHECK_ERR(
	glVertexAttribPointer(
		3,
		1,
		GL_FLOAT,
		GL_FALSE,
		0,
		nullptr
	)
);

GL_CHECK_ERR(
	glEnableVertexAttribArray(3)
);
#endif
    
    GL_CHECK_ERR(glDrawArrays(GL_TRIANGLES, 0, indices));
    
#ifndef VERTEX_ARRAYS_ENABLED
    GL_CHECK_ERR(glDisableVertexAttribArray(0));
    GL_CHECK_ERR(glDisableVertexAttribArray(1));
    GL_CHECK_ERR(glDisableVertexAttribArray(2));
    GL_CHECK_ERR(glDisableVertexAttribArray(3));
    GL_CHECK_ERR(glBindBuffer(GL_ARRAY_BUFFER, 0));
#endif
}

bool Chunk::isDirty(const map_t& map) {
#ifndef EDITOR
    if ( dirtyCacheValid && dirtyCacheTick == ticks )
    {
        return dirtyCacheValue;
    }
#endif

    bool dirty = tiles.empty();
    const Sint32* mapTiles = dirty
        ? nullptr
        : map.tilesForPlayableFloorRendering(playableFloor);
    if ( !dirty && !mapTiles )
    {
        dirty = true;
    }
    if ( !dirty )
    {
        for ( int u = 0; u < w; ++u )
        {
            const int off0 = u * h * MAPLAYERS;
            const int off1 = (u + x) * map.height * MAPLAYERS + y * MAPLAYERS;
            const int size = MAPLAYERS * h;
            assert(off0 + size <= w * h * MAPLAYERS);
            assert(off1 + size <= map.width * map.height * MAPLAYERS);
            if ( memcmp(&tiles[off0], &mapTiles[off1], size * sizeof(Sint32)) )
            {
                dirty = true;
                break;
            }
        }
    }

#ifndef EDITOR
    dirtyCacheTick = ticks;
    dirtyCacheValue = dirty;
    dirtyCacheValid = true;
#endif
    return dirty;
}

void clearChunks() {
    chunksByPlayableFloor.clear();

    // A newly loaded map may have the same dimensions but different floor data.
    currentSkyLayer = -1;
    currentSkyPlayableFloor = DEFAULT_PLAYABLE_FLOOR;
}

bool PreparedChunkCache::readyFor(const map_t& sourceMap,
    const PlayableFloorId playableFloor,
    const std::string& expectedMapInstanceKey) const noexcept
{
    if (!prepared || caches.size() != 1
        || sourceTiles == nullptr
        || sourceMap.width != sourceWidth
        || sourceMap.height != sourceHeight
        || sourcePlayableFloor != playableFloor
        || mapInstanceKey != expectedMapInstanceKey
        || sourceMap.tilesForPlayableFloorRendering(playableFloor)
            != sourceTiles
        || sourceWidth <= 0 || sourceHeight <= 0
        || sourceWidth > std::numeric_limits<int>::max() - 3
        || sourceHeight > std::numeric_limits<int>::max() - 3)
    {
        return false;
    }

    constexpr int chunkSize = 4;
    const std::size_t chunksWide = static_cast<std::size_t>(
        (sourceWidth + chunkSize - 1) / chunkSize);
    const std::size_t chunksHigh = static_cast<std::size_t>(
        (sourceHeight + chunkSize - 1) / chunkSize);
    if (chunksWide == 0 || chunksHigh == 0
        || chunksWide > std::numeric_limits<std::size_t>::max() / chunksHigh
        || expectedChunkCount != chunksWide * chunksHigh)
    {
        return false;
    }

    const auto floorCache = caches.find(playableFloor);
    if (floorCache == caches.end()
        || floorCache->second.chunks.size() != expectedChunkCount
        || floorCache->second.illusionVisualRevision != illusionVisualRevision)
    {
        return false;
    }
#ifndef EDITOR
    if (IllusionMagic::visualRevision() != illusionVisualRevision)
    {
        return false;
    }
#endif
    return true;
}

bool prepareChunkCache(const map_t& sourceMap,
    const PlayableFloorId playableFloor,
    const std::string& mapInstanceKey,
    PreparedChunkCache& prepared,
    std::string& error)
{
#ifdef AUTOMATIA_GAME_TEST_SEAMS
    chunkCacheTestSnapshotCount = 0;
#endif
    const auto setError = [&error](const char* message) noexcept
    {
        try
        {
            error = message;
        }
        catch (...)
        {
            error.clear();
        }
    };
    if (prepared.prepared || !prepared.caches.empty())
    {
        setError("prepared chunk cache token is already populated");
        return false;
    }
    const Sint32* const sourceTiles =
        sourceMap.tilesForPlayableFloorRendering(playableFloor);
    if (sourceMap.width <= 0 || sourceMap.height <= 0
        || sourceMap.width > std::numeric_limits<int>::max() - 3
        || sourceMap.height > std::numeric_limits<int>::max() - 3
        || !sourceTiles)
    {
        setError("candidate map has no renderable tiles for the requested floor");
        return false;
    }

    try
    {
        PreparedChunkCache staged;
        staged.sourceTiles = sourceTiles;
        staged.sourceWidth = sourceMap.width;
        staged.sourceHeight = sourceMap.height;
        staged.sourcePlayableFloor = playableFloor;
        staged.mapInstanceKey = mapInstanceKey;
        auto inserted = staged.caches.emplace(
            playableFloor, FloorChunkCache{});
        if (!inserted.second)
        {
            setError("could not allocate candidate chunk-cache entry");
            return false;
        }
        FloorChunkCache& floorCache = inserted.first->second;
#ifndef EDITOR
        const std::uint64_t sourceRevision = IllusionMagic::visualRevision();
        floorCache.illusionVisualRevision = sourceRevision;
#else
        constexpr std::uint64_t sourceRevision = 0;
#endif
        constexpr int chunkSize = 4;
        const int chunksWide = (sourceMap.width + chunkSize - 1) / chunkSize;
        const int chunksHigh = (sourceMap.height + chunkSize - 1) / chunkSize;
        if (chunksWide <= 0 || chunksHigh <= 0
            || static_cast<std::size_t>(chunksWide)
                > std::numeric_limits<std::size_t>::max()
                    / static_cast<std::size_t>(chunksHigh))
        {
            setError("candidate chunk-grid dimensions overflow");
            return false;
        }
        const std::size_t chunkCount = static_cast<std::size_t>(chunksWide)
            * static_cast<std::size_t>(chunksHigh);
        floorCache.chunks.reserve(chunkCount);
        const bool fallbackCeiling = shouldGenerateFallbackCeiling(
            shouldDrawClouds(sourceMap));
        for (int x = 0; x < sourceMap.width; x += chunkSize)
        {
            for (int y = 0; y < sourceMap.height; y += chunkSize)
            {
                floorCache.chunks.emplace_back();
                if (!floorCache.chunks.back().build(
                        sourceMap, fallbackCeiling, x, y,
                        chunkSize, chunkSize, playableFloor, mapInstanceKey))
                {
                    setError("candidate chunk CPU or GPU construction failed");
                    return false;
                }
#ifdef AUTOMATIA_GAME_TEST_SEAMS
                if (chunkCacheTestSnapshotCount < MAX_CHUNK_TEST_SNAPSHOT_COUNT)
                {
                    const Chunk& chunk = floorCache.chunks.back();
                    const std::size_t snapshot = chunkCacheTestSnapshotCount++;
                    chunkCacheTestObjectNames[snapshot][0] = chunk.vao;
                    chunkCacheTestObjectNames[snapshot][1] = chunk.vbo_positions;
                    chunkCacheTestObjectNames[snapshot][2] = chunk.vbo_texcoords;
                    chunkCacheTestObjectNames[snapshot][3] = chunk.vbo_colors;
                    chunkCacheTestObjectNames[snapshot][4] = chunk.vbo_lightlayers;
                    chunkCacheTestIndexCounts[snapshot] = chunk.indices;
                }
                if (chunkCacheTestFailureAfterSuccessfulBuilds > 0
                    && static_cast<std::size_t>(chunkCacheTestFailureAfterSuccessfulBuilds)
                        == chunkCacheTestSnapshotCount)
                {
                    chunkCacheTestFailureAfterSuccessfulBuilds = -1;
                    setError("injected candidate chunk-cache preparation failure");
                    return false;
                }
#endif
            }
        }
#ifndef EDITOR
        if (IllusionMagic::visualRevision() != sourceRevision)
        {
            setError("illusion overlay state changed during chunk construction");
            return false;
        }
#endif
        staged.expectedChunkCount = chunkCount;
        staged.illusionVisualRevision = sourceRevision;
        error.clear();
        prepared.caches.swap(staged.caches);
        prepared.sourceTiles = staged.sourceTiles;
        prepared.sourceWidth = staged.sourceWidth;
        prepared.sourceHeight = staged.sourceHeight;
        prepared.sourcePlayableFloor = staged.sourcePlayableFloor;
        prepared.expectedChunkCount = staged.expectedChunkCount;
        prepared.illusionVisualRevision = staged.illusionVisualRevision;
        prepared.mapInstanceKey.swap(staged.mapInstanceKey);
        prepared.prepared = true;
        return true;
    }
    catch (...)
    {
        setError("candidate chunk-cache allocation failed");
        return false;
    }
}

void commitPreparedChunkCache(PreparedChunkCache& prepared) noexcept
{
    if (!prepared.prepared || prepared.caches.size() != 1
        || prepared.sourceTiles == nullptr
        || prepared.expectedChunkCount == 0)
    {
        printlog("[World State] Refusing to commit an incomplete prepared chunk cache.");
        return;
    }
    chunksByPlayableFloor.swap(prepared.caches);
    prepared.sourceTiles = nullptr;
    prepared.sourceWidth = 0;
    prepared.sourceHeight = 0;
    prepared.sourcePlayableFloor = DEFAULT_PLAYABLE_FLOOR;
    prepared.expectedChunkCount = 0;
    prepared.illusionVisualRevision = 0;
    prepared.mapInstanceKey.clear();
    prepared.prepared = false;
    // The candidate's sky plane is derived from its authored map geometry.
    // Force the first destination draw to rebuild that map-affine resource.
    currentSkyLayer = -1;
    currentSkyPlayableFloor = DEFAULT_PLAYABLE_FLOOR;
}

void createChunks(PlayableFloorId playableFloor) {
    PreparedChunkCache prepared;
    std::string error;
    if (!prepareChunkCache(map, playableFloor, {}, prepared, error))
    {
        printlog("[OpenGL] Failed to rebuild chunks for floor %d: %s.",
            static_cast<int>(playableFloor), error.c_str());
        return;
    }
    if (!prepared.readyFor(map, playableFloor, {}))
    {
        printlog("[OpenGL] Prepared chunk cache is not bound to the active map for floor %d.",
            static_cast<int>(playableFloor));
        return;
    }
    const auto staged = prepared.caches.find(playableFloor);
    if (staged == prepared.caches.end())
    {
        printlog("[OpenGL] Prepared chunk cache is missing floor %d.",
            static_cast<int>(playableFloor));
        return;
    }
    const auto current = chunksByPlayableFloor.find(playableFloor);
    if (current != chunksByPlayableFloor.end())
    {
        current->second.chunks.swap(staged->second.chunks);
        std::swap(current->second.illusionVisualRevision,
            staged->second.illusionVisualRevision);
        return;
    }
    try
    {
        chunksByPlayableFloor.emplace(playableFloor,
            std::move(staged->second));
    }
    catch (...)
    {
        printlog("[OpenGL] Could not publish rebuilt chunks for floor %d.",
            static_cast<int>(playableFloor));
    }
}

void updateChunks() {
    static int cachedW = -1;
    static int cachedH = -1;
    if (cachedW != map.width || cachedH != map.height) {
        cachedW = map.width;
        cachedH = map.height;
        clearChunks();
        createChunks(DEFAULT_PLAYABLE_FLOOR);
    }
}

#ifndef EDITOR
static ConsoleCommand ccmd_build_test_chunk("/build_test_chunk", "builds a chunk covering the whole level",
    [](int argc, const char* argv[]){
    auto& chunks = chunkCacheForFloor(DEFAULT_PLAYABLE_FLOOR).chunks;
    chunks.emplace_back();
    auto& chunk = chunks.back();
    chunk.build(map, !shouldDrawClouds(map), 0, 0, map.width, map.height, DEFAULT_PLAYABLE_FLOOR);
    });

static ConsoleCommand ccmd_update_chunks("/updatechunks", "rebuilds all chunks",
    [](int argc, const char* argv[]){
    clearChunks();
    createChunks();
    });
#endif
