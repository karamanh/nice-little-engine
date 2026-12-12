#include "particles.h"

#include "render_command.h"
#include "shader.h"

#include "gl.h"

#include <algorithm>

#include <glm/gtc/type_ptr.hpp>

namespace nle
{

namespace
{

/**
 * @brief The whole simulation, as a function of an index and the clock.
 *
 * Every particle works out where it is from gl_InstanceID and u_time and
 * nothing else. There is no buffer of positions to update, no ping-pong, no
 * read-back -- which is what makes an emitter cost one draw call and no CPU
 * time, and is also why a particle cannot be told anything: it has no memory
 * to tell it into.
 *
 * The randomness is a hash of the index, so it is the same every frame and
 * the same on every machine. A particle that jittered between frames because
 * its "random" direction was re-rolled would be a firefly, not a flame.
 */
const char* PARTICLE_VERTEX = R"(
#version 330 core

layout (location = 0) in vec2 a_corner;

uniform mat4 u_model;
uniform mat4 u_view;
uniform mat4 u_projection;

uniform float u_time;
uniform float u_lifetime;
uniform float u_speed;
uniform float u_size;
uniform float u_radius;
uniform vec3  u_span;
uniform vec4  u_path[12];
uniform int   u_path_count;
uniform int   u_count;
uniform int   u_style;
uniform int   u_once;
uniform float u_births;
uniform vec4  u_spots[64];
uniform vec4  u_spot_tints[64];

out float v_age;
out vec2  v_corner;
out float v_tone;
out vec4  v_tint;

/// Three uncorrelated numbers in [0,1) from one index. Cheap and good enough
/// that no two particles of a few hundred visibly share a path.
vec3 hash3(float n)
{
    return fract(sin(vec3(n, n + 17.13, n + 41.71)) * vec3(43758.5453, 22578.1459, 19642.3491));
}

void main()
{
    float index = float(gl_InstanceID);
    vec3 r = hash3(index);

    // Spread the births evenly through the cycle, so the stream is steady
    // rather than pulsing all together.
    float phase = float(gl_InstanceID) / float(max(u_count, 1));
    float age = fract(u_time / u_lifetime + phase);

    // Once: born within the first u_births seconds, alive for one life,
    // and then nowhere -- pushed outside the clip volume, which is cheaper
    // than anything the fragment stage could do with it.
    if(u_once == 1)
    {
        age = (u_time - phase * u_births) / u_lifetime;

        if(age < 0.0 || age >= 1.0)
        {
            gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
            v_age = 1.0;
            v_corner = vec2(1.0);
            v_tone = 0.0;
            v_tint = vec4(1.0);
            return;
        }
    }

    float seconds = age * u_lifetime;

    // How far something flung out has got: quick at first and slowing, the
    // way a thing thrown through air goes. Only for one that lives once; a
    // loop has no first instant to be quick in.
    float eased = 1.0 - (1.0 - age) * (1.0 - age);

    // A direction that does not change for the life of this particle.
    float angle = r.x * 6.2831853;
    vec2 around = vec2(cos(angle), sin(angle));

    vec3 local = vec3(0.0);
    float size = u_size;

    // How far along the span, or the path, this one is born.
    float where = fract(r.z + phase);

    if(u_style == 0)
    {
        // Flame: up, wavering, narrowing to nothing.
        float wobble = sin(u_time * 3.1 + index) * 0.12 * age;

        local = vec3(around.x * u_radius * (0.35 + r.y * 0.65) + wobble,
                     seconds * u_speed,
                     around.y * u_radius * (0.35 + r.y * 0.65));

        // Wide at the base, pinched at the top, which is what reads as fire
        // rather than as a column of dots.
        size *= (0.45 + r.z * 0.55) * (1.0 - age * 0.75);
    }
    else if(u_style == 1)
    {
        // Cloud: outward and gently down, keeping its size.
        //
        // Born anywhere inside the radius rather than exactly on it. Born on
        // it, a large emitter drew a ring with nothing in the middle -- fine
        // for a puff of frost on a staff, where the radius is a few
        // centimetres and nobody can tell, and obviously wrong the moment
        // one is asked to fill a blizzard eight units across.
        float out_by = u_radius * (0.3 + r.y * 0.7) + seconds * u_speed * 0.5;

        local = vec3(around.x * out_by,
                     (r.y - 0.65) * seconds * u_speed * 0.6,
                     around.y * out_by);

        size *= (0.6 + r.z * 0.8) * (1.0 - age * 0.3);
    }
    else if(u_style == 3)
    {
        // Falling: born high and spread across the whole circle, coming
        // down with a little sway. The square root is what spreads them
        // evenly over a disc -- without it they bunch in the middle, since
        // there is far more circle near the rim than near the centre.
        float spread = u_radius * sqrt(r.y);
        float sway = sin(seconds * 2.3 + r.z * 6.283) * u_radius * 0.06;

        local = vec3(around.x * spread + sway,
                     u_radius * 1.5 - seconds * u_speed,
                     around.y * spread);

        size *= (0.5 + r.z * 0.6);
    }
    else if(u_style == 4)
    {
        // Swirl: out from the middle and turning, arriving at the rim as it
        // dies. An explosion is a front that travels, so every particle
        // starts at the centre rather than somewhere inside the circle.
        float out_by = u_radius * (u_once == 1 ? eased : age);
        float turn = age * 2.4 + r.z * 6.283;

        vec2 spun = vec2(around.x * cos(turn) - around.y * sin(turn),
                         around.x * sin(turn) + around.y * cos(turn));

        local = vec3(spun.x * out_by,
                     (0.15 + r.y * 0.85) * u_radius * 0.35 * age,
                     spun.y * out_by);

        size *= (0.5 + r.z * 0.7) * (1.0 - age * 0.6);
    }
    else if(u_style == 5)
    {
        // Bolt: a narrow column falling fast. Almost no spread, so it reads
        // as one thing coming down rather than as weather.
        float spread = u_radius * 0.07 * (r.y - 0.5);

        local = vec3(around.x * u_radius * 0.05 + spread,
                     u_radius * 1.6 - seconds * u_speed,
                     around.y * u_radius * 0.05);

        // Brightest as it arrives, which is where the eye ends up.
        size *= (0.4 + r.z * 0.5) * (0.35 + age * 0.65);
    }
    else if(u_style == 6)
    {
        // Arc: the whole of it strikes at once, so its age is the strike's
        // rather than each particle's, and which strike this is decides its
        // shape and whether it happens at all.
        age = fract(u_time / u_lifetime);
        float strike = floor(u_time / u_lifetime);

        float t = fract(r.z * 7.31 + r.y);

        // Six crooked legs from a radius and a half up to the emitter. The
        // ends wander less than the middle, so it lands on what it hits.
        float legs = 6.0;
        float k = floor(t * legs);
        float along = fract(t * legs);

        vec2 a = (hash3(strike * 13.0 + k).xy - 0.5) * u_radius * 0.9 * min(k, legs - k) / 3.0;
        vec2 b = (hash3(strike * 13.0 + k + 1.0).xy - 0.5) * u_radius * 0.9
               * min(k + 1.0, legs - k - 1.0) / 3.0;

        vec2 sideways = mix(a, b, along);
        float height = u_radius * 1.5 * (1.0 - (k + along) / legs);

        local = vec3(sideways.x, height, sideways.y);

        // Given a path, the strike runs along it instead of coming down onto
        // its end: more legs, for a longer way to go, each wandering off the
        // line in any direction and both ends on it.
        if(u_path_count > 1)
        {
            legs = 14.0;
            k = floor(t * legs);
            along = fract(t * legs);

            vec3 c = (hash3(strike * 13.0 + k) - 0.5) * u_radius * min(1.0, min(k, legs - k));
            vec3 d = (hash3(strike * 13.0 + k + 1.0) - 0.5) * u_radius
                   * min(1.0, min(k + 1.0, legs - k - 1.0));

            local = mix(c, d, along);
            where = (k + along) / legs;
        }

        // Thin, and gone between strikes that do not happen.
        float strikes = step(hash3(strike * 3.7).x, u_speed);
        size *= (0.55 + r.x * 0.45) * strikes;
    }
    else if(u_style == 7)
    {
        // Orbit: evenly round a flat ring, turning, each bobbing a little out
        // of step with the next. Never born and never dying -- its age is a
        // twinkle, kept young so the stars stay bright.
        float slot = index / float(max(u_count, 1)) * 6.2831853;
        float turn = u_time * u_speed + slot;
        float bob = sin(u_time * 3.0 + slot * 2.0) * u_radius * 0.15;

        local = vec3(cos(turn) * u_radius, bob, sin(turn) * u_radius);

        age = 0.1 + 0.1 * sin(u_time * 7.0 + index * 2.3);
        size *= 0.85 + 0.25 * sin(u_time * 6.0 + index * 1.7);
    }
    else if(u_style == 8)
    {
        // Vortex: round the axis and up it at once. Narrow and quick at the
        // foot, wider as it climbs, the way a column of wind opens out --
        // and each particle a little in or out of the line, so it is a
        // funnel rather than a coil of wire.
        float ring = u_radius * (0.45 + 0.55 * age) * (0.8 + r.y * 0.4);
        float turn = angle + u_time * u_speed + age * 3.5;

        local = vec3(cos(turn) * ring,
                     age * u_radius * 1.1 + r.z * 0.15,
                     sin(turn) * ring);

        size *= (0.5 + r.z * 0.6) * (1.0 - age * 0.45);
    }
    else if(u_style == 9)
    {
        // Mist: born anywhere round a short cylinder about the emitter's up,
        // turning slowly round it and drifting up a little, swelling as it
        // goes -- a cold breath hanging about the thing, not a stream.
        float turn = angle + seconds * u_speed;
        float ring = u_radius * (0.8 + r.y * 0.4);

        local = vec3(cos(turn) * ring,
                     (r.z - 0.5) * u_radius * 2.2 + seconds * u_radius * 0.12,
                     sin(turn) * ring);

        size *= (0.7 + r.z * 0.6) * (0.8 + age * 0.5);
    }
    else if(u_style == 10)
    {
        // Converge: from a shell at the radius in to the middle, turning on
        // the way. Eased, so each one drifts at first and is pulled hard at
        // the end, which is what makes it read as drawn in rather than
        // merely moving.
        vec3 from = normalize(vec3(around.x, (r.y - 0.25) * 1.5, around.y));
        float left = 1.0 - age * age;
        float turn = age * u_speed * (r.z > 0.5 ? 1.0 : -1.0);

        vec2 spun = vec2(from.x * cos(turn) - from.z * sin(turn),
                         from.x * sin(turn) + from.z * cos(turn));

        local = vec3(spun.x, from.y, spun.y) * u_radius * (0.75 + r.z * 0.25) * left;

        size *= (0.45 + r.z * 0.5) * (0.6 + age * 0.6);
    }
    else if(u_style == 11)
    {
        // Coil: round the up axis on a ring, sliding back down it with age,
        // every other one half a turn on from the last.
        float strand = mod(index, 2.0) * 3.14159265;
        float turn = u_time * u_speed + strand + (r.x - 0.5) * 0.5 - age * 5.0;
        float ring = u_radius * (0.85 + 0.3 * r.y) * (1.0 - 0.35 * age);

        local = vec3(cos(turn) * ring, -age * u_radius * 7.0, sin(turn) * ring);

        size *= (0.6 + r.z * 0.5) * (1.0 - age * 0.55);
    }
    else if(u_style == 13)
    {
        // Shell: every way at once from the middle, quick at first and
        // slowing to a hang, and sagging under its own weight at the end.
        float high = r.y * 2.0 - 1.0;
        float flat_way = sqrt(max(1.0 - high * high, 0.0));
        vec3 way = vec3(around.x * flat_way, high, around.y * flat_way);

        float out_by = u_radius * (u_once == 1 ? eased : age) * (0.82 + 0.18 * r.z);

        local = way * out_by - vec3(0.0, u_speed * age * age, 0.0);

        size *= (0.7 + r.z * 0.5) * (1.0 - age * 0.45);
    }
    else if(u_style == 12)
    {
        // Wave: flat out to the rim, a little ragged at the front, licking
        // up and down as it goes.
        float out_by = u_radius * (u_once == 1 ? eased : age) * (0.9 + 0.1 * r.y);
        float lick = u_speed * r.z * (0.5 + 0.5 * sin(u_time * 9.0 + index * 1.7)) * sin(age * 3.14159265);

        local = vec3(around.x * out_by, lick, around.y * out_by);

        size *= (0.55 + r.z * 0.6) * (0.7 + age * 0.6);
    }
    else
    {
        // Spark: straight out, fast, gone. Born inside the radius for the
        // same reason a cloud is -- a ring of sparks around an empty middle
        // is not a field of lightning.
        float reach = u_once == 1 ? eased * u_lifetime * u_speed * 1.6
                                  : seconds * u_speed * 2.2;
        float up = (r.y - 0.4) * 1.6;

        local = normalize(vec3(around.x, up, around.y))
              * (u_radius * (0.25 + r.z * 0.75) + reach);

        size *= (0.25 + r.z * 0.4) * (1.0 - age) * (1.0 - age);
    }

    vec3 centre = (u_model * vec4(local, 1.0)).xyz;

    // Born along a line rather than at a point, for a thing that glows down
    // its length. Added after the model transform because the span is given
    // in world terms: only the birthplace moves, so a flame spread along a
    // blade still rises rather than running along it.
    if(u_path_count > 1)
    {
        // Or along a bent one: the stretch of the path this one falls in,
        // and how far through that stretch.
        vec3 on_path = u_path[0].xyz;

        for(int i = 1; i < 12; ++i)
        {
            if(i >= u_path_count)
            {
                break;
            }

            on_path = u_path[i].xyz;

            if(where <= u_path[i].w)
            {
                float stretch = max(u_path[i].w - u_path[i - 1].w, 0.00001);

                on_path = mix(u_path[i - 1].xyz, u_path[i].xyz,
                              clamp((where - u_path[i - 1].w) / stretch, 0.0, 1.0));
                break;
            }
        }

        centre += on_path;
    }
    else
    {
        centre += u_span * where;
    }

    // A glow stands where it was told to, in the world's own terms, as wide
    // as it was told, breathing a little; it was never born and does not
    // age.
    v_tint = vec4(1.0);

    if(u_style == 14)
    {
        vec4 spot = u_spots[gl_InstanceID];

        centre = spot.xyz;
        size = spot.w * (1.0 + 0.035 * sin(u_time * 1.3 + index * 2.4));
        age = 0.0;
        v_tint = u_spot_tints[gl_InstanceID];

        // Brought a little towards the eye, by less than half its width: a
        // quad as wide as a glow, standing where its lamp does, is half
        // under the ground the lamp stands on, and the ground cut it off in
        // a line. Nearer, it lies over what is round the lamp as light
        // would, and is still behind whatever stands well in front of it.
        vec3 eye = -(transpose(mat3(u_view)) * u_view[3].xyz);
        vec3 to_eye = eye - centre;
        float away = length(to_eye);

        centre += to_eye / max(away, 0.001) * min(size * 0.45, away * 0.5);
    }

    // Turned to face the camera by building the quad in view space, which is
    // the cheapest billboard there is: no per-particle matrix, no cross
    // products, just the two axes the view already has.
    vec3 right = vec3(u_view[0][0], u_view[1][0], u_view[2][0]);
    vec3 up    = vec3(u_view[0][1], u_view[1][1], u_view[2][1]);

    vec3 world = centre + (right * a_corner.x + up * a_corner.y) * size;

    gl_Position = u_projection * u_view * vec4(world, 1.0);

    v_age = age;
    v_corner = a_corner;
    v_tone = r.y;
}
)";

/**
 * @brief A soft round dot, faded at the edge and over its life.
 *
 * No texture: a circle with a soft edge is two instructions and always the
 * right resolution, and an emitter that needs no files is an emitter that
 * cannot be missing one.
 */
const char* PARTICLE_FRAGMENT = R"(
#version 330 core

in float v_age;
in vec2  v_corner;
in float v_tone;
in vec4  v_tint;

uniform vec3  u_born;
uniform vec3  u_dying;
uniform float u_intensity;
uniform int   u_style;
uniform int   u_dark;

out vec4 frag_color;

void main()
{
    // Round, and soft at the rim. Squared so the falloff is gentler in the
    // middle than at the edge.
    float r = length(v_corner) * 2.0;
    float fall = clamp(1.0 - r, 0.0, 1.0);
    fall *= fall;

    // A star for one going round a dazed head: four points, the curve whose
    // arms run out along the axes, with a little glow left at its heart.
    if(u_style == 7)
    {
        vec2 c = abs(v_corner * 2.0);
        float star = clamp(1.0 - (pow(c.x, 0.55) + pow(c.y, 0.55)), 0.0, 1.0);
        fall = max(star * 1.6, fall * 0.35);
    }

    if(fall <= 0.001)
    {
        discard;
    }

    // A glow, in its own colour and as bright as it was told, falling away
    // from its heart as light does through air: by the same share with
    // every step out, so most of it is close about the lamp and the rest is
    // a long faint skirt. Less what is left at the rim, so that it ends at
    // nothing and not at an edge. No life to fade over.
    if(u_style == 14)
    {
        const float STEEP = 3.2;
        const float AT_RIM = 0.04076;   // exp(-STEEP)

        float glow = max(exp(-STEEP * r) - AT_RIM, 0.0) / (1.0 - AT_RIM);

        frag_color = vec4(v_tint.rgb * u_intensity, glow * v_tint.a);
        return;
    }

    // Bright at birth, guttering out. The fade is on alpha rather than on
    // colour, because these are drawn additively and a colour fading to black
    // is already invisible.
    float life = 1.0 - v_age;

    // Mist comes and goes softly at both ends: nothing in it starts bright.
    if(u_style == 9)
    {
        life = sin(v_age * 3.14159265);
    }

    // Gathering in: faint far out, brightest arriving, gone into the middle.
    if(u_style == 10)
    {
        life = smoothstep(0.0, 0.45, v_age) * (1.0 - smoothstep(0.9, 1.0, v_age));
    }

    // A wave holds its light until it is nearly at the rim.
    if(u_style == 12)
    {
        life = 1.0 - smoothstep(0.65, 1.0, v_age);
    }

    // A shell's sparks hang lit and then gutter, each at its own moment.
    if(u_style == 13)
    {
        life = 1.0 - smoothstep(0.5 + 0.25 * v_tone, 1.0, v_age);
    }

    vec3 colour = mix(u_born, u_dying, v_age);

    // Mist is many wisps, not one colour: each its own shade, lighter or
    // darker, some leaning blue and some purple, so it reads as cloud with
    // depth to it rather than a flat smear.
    if(u_style == 9)
    {
        vec3 lean = mix(vec3(0.85, 0.95, 1.25), vec3(1.15, 0.88, 1.2), v_tone);
        colour *= lean * mix(0.6, 1.45, fract(v_tone * 7.31));
    }

    // Dark ones are laid over, as solid as their intensity says, rather than
    // added: added, a dark colour is nothing at all.
    if(u_dark == 1)
    {
        frag_color = vec4(colour, fall * life * u_intensity);
        return;
    }

    frag_color = vec4(colour * u_intensity, fall * life * life);
}
)";

/// One quad, shared by every emitter in the process. Two triangles is all the
/// geometry a particle system needs; everything else is the shader.
GLuint g_vao = 0;
GLuint g_vbo = 0;
GLuint g_ebo = 0;

ref<::nle::shader> g_shader;

} // namespace

void particle_emitter::ensure_resources()
{
    if(g_vao != 0)
    {
        return;
    }

    const float corners[] = {
        -0.5f, -0.5f,
         0.5f, -0.5f,
         0.5f,  0.5f,
        -0.5f,  0.5f,
    };

    const unsigned int indices[] = { 0, 1, 2, 2, 3, 0 };

    glGenVertexArrays(1, &g_vao);
    glBindVertexArray(g_vao);

    glGenBuffers(1, &g_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(corners), corners, GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);

    glGenBuffers(1, &g_ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g_ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);

    glBindVertexArray(0);

    g_shader = make_ref<::nle::shader>(PARTICLE_VERTEX, PARTICLE_FRAGMENT,
                                      shader_source::memory);

    // The constructor only keeps the source; nothing is compiled or linked
    // until it is asked for. A shader that was never loaded has program zero
    // and draws nothing at all, perfectly silently.
    g_shader->load();
}

particle_emitter::particle_emitter()
{
}

particle_emitter::~particle_emitter()
{
}

void particle_emitter::set_count(size_t count)
{
    m_count = count;
}

size_t particle_emitter::count() const
{
    return m_count;
}

void particle_emitter::set_style(particle_style style)
{
    m_style = style;
}

particle_style particle_emitter::style() const
{
    return m_style;
}

void particle_emitter::set_colours(const glm::vec3& born, const glm::vec3& dying)
{
    m_born = born;
    m_dying = dying;
}

void particle_emitter::set_lifetime(float seconds)
{
    m_lifetime = seconds > 0.0f ? seconds : 0.001f;
}

void particle_emitter::set_speed(float units_per_second)
{
    m_speed = units_per_second;
}

void particle_emitter::set_size(float size)
{
    m_size = size;
}

float particle_emitter::size() const
{
    return m_size;
}

void particle_emitter::set_radius(float radius)
{
    m_radius = radius;
}

float particle_emitter::radius() const
{
    return m_radius;
}

void particle_emitter::set_span(const glm::vec3& span)
{
    m_span = span;
}

const glm::vec3& particle_emitter::span() const
{
    return m_span;
}

void particle_emitter::set_path(const std::vector<glm::vec3>& points)
{
    m_path.clear();

    if(points.size() < 2)
    {
        return;
    }

    const size_t count = std::min(points.size(), MOST_PATH_POINTS);

    float length = 0.0f;

    for(size_t i = 0; i < count; ++i)
    {
        if(i > 0)
        {
            length += glm::length(points[i] - points[i - 1]);
        }

        m_path.emplace_back(points[i], length);
    }

    // No length is no path: every point in one place, which a span of
    // nothing already says.
    if(length <= 0.0f)
    {
        m_path.clear();
        return;
    }

    for(glm::vec4& point : m_path)
    {
        point.w /= length;
    }

    // The shader's array is always the whole of it, so what is not used is
    // sent as the last point rather than as whatever was there before.
    m_path.resize(MOST_PATH_POINTS, m_path.back());
    m_path_count = static_cast<int>(count);
}

void particle_emitter::set_spots(const std::vector<glm::vec4>& places, const std::vector<glm::vec4>& tints)
{
    const size_t count = std::min(places.size(), MOST_SPOTS);

    m_spots.assign(places.begin(), places.begin() + static_cast<std::ptrdiff_t>(count));
    m_spot_tints.assign(tints.begin(), tints.begin() + static_cast<std::ptrdiff_t>(std::min(tints.size(), count)));

    // The shader's arrays are always the whole of them: what is not used is
    // nowhere, and white.
    m_spots.resize(MOST_SPOTS, glm::vec4(0.0f));
    m_spot_tints.resize(MOST_SPOTS, glm::vec4(1.0f));

    m_count = count;
}

void particle_emitter::set_intensity(float intensity)
{
    m_intensity = intensity;
}

float particle_emitter::intensity() const
{
    return m_intensity;
}

void particle_emitter::set_thin_with_distance(bool thin)
{
    m_thin_with_distance = thin;
}

void particle_emitter::set_dark(bool dark)
{
    m_dark = dark;
}

void particle_emitter::set_once(bool once, float births_over)
{
    m_once = once;
    m_births_over = std::max(births_over, 0.0f);
}

void particle_emitter::render(render_command_buffer& command_buffer,
                              const render_context& context)
{
    if(m_count == 0 || !visible())
    {
        return;
    }

    ensure_resources();

    m_clock += context.delta_time;

    // All of them close by, thinning out from fifteen metres to a fifth of
    // them at sixty, and none past that: a crowd far off costs nothing.
    size_t drawn = m_count;

    if(m_thin_with_distance)
    {
        const float away = glm::length(glm::vec3(transform_matrix()[3]) - context.eye_position);

        if(away > 60.0f)
        {
            return;
        }

        const float share = 1.0f - 0.8f * std::clamp((away - 15.0f) / 45.0f, 0.0f, 1.0f);
        drawn = std::max<size_t>(1, static_cast<size_t>(static_cast<float>(m_count) * share));
    }

    command_buffer.use_shader(g_shader);

    command_buffer.set_uniform("u_model", transform_matrix());
    command_buffer.set_uniform("u_view", context.view);
    command_buffer.set_uniform("u_projection", context.projection);

    command_buffer.set_uniform("u_time", m_clock);
    command_buffer.set_uniform("u_lifetime", m_lifetime);
    command_buffer.set_uniform("u_speed", m_speed);
    command_buffer.set_uniform("u_size", m_size);
    command_buffer.set_uniform("u_radius", m_radius);
    command_buffer.set_uniform("u_span", m_span);

    // One shader for every emitter, so the count is said each time: a path
    // left over from the last one drawn is somebody else's bow.
    command_buffer.set_uniform("u_path_count", m_path.empty() ? 0 : m_path_count);

    if(!m_path.empty())
    {
        command_buffer.set_uniform("u_path[0]", m_path);
    }

    // One shader for every emitter here too: a glow says where it stands
    // each time it is drawn, and nothing else reads it.
    if(m_style == particle_style::glow && !m_spots.empty())
    {
        command_buffer.set_uniform("u_spots[0]", m_spots);
        command_buffer.set_uniform("u_spot_tints[0]", m_spot_tints);
    }
    command_buffer.set_uniform("u_count", static_cast<int>(drawn));
    command_buffer.set_uniform("u_style", static_cast<int>(m_style));
    command_buffer.set_uniform("u_once", m_once ? 1 : 0);
    command_buffer.set_uniform("u_births", m_births_over);

    command_buffer.set_uniform("u_born", m_born);
    command_buffer.set_uniform("u_dying", m_dying);
    command_buffer.set_uniform("u_intensity", m_intensity);
    command_buffer.set_uniform("u_dark", m_dark ? 1 : 0);

    // Added to what is already there, and writing no depth: overlapping
    // particles should brighten each other rather than the nearest one
    // hiding the rest, and a cloud of them should not stop the world behind
    // it being drawn.
    command_buffer.set_blending(m_dark ? blend_mode::alpha : blend_mode::additive);
    command_buffer.set_depth_mask(false);

    command_buffer.draw_elements_instanced(GL_TRIANGLES, g_vao, g_ebo, 6, drawn);

    // Put back, or everything drawn after this is a glow too.
    command_buffer.set_depth_mask(true);
    command_buffer.set_blending(blend_mode::none);
}

} // namespace nle
