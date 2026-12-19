/**
 * @file window_glfw.h
 * @author Hasan Karaman (hk@hasankaraman.dev)
 * @brief 
 * @version 0.1
 * @date 2024-02-09
 * 
 * @copyright Copyright (c) 2024
 * 
 */

#pragma once

#include <GL/glew.h>
#include <GLFW/glfw3.h>

#include <string>
#include <functional>

#include "window.hpp"
#include "input_handler_glfw.h"
#include "../core/ref.h"

namespace nle
{

class window_glfw : public window<GLFWwindow*> {
public:
    window_glfw(unsigned int width, unsigned int height, const std::string& title = NLE_WINDOW_DEFAULT_TITLE);
    ~window_glfw();

    void display();
    void close();

    void set_mode(window_mode mode) override;
    window_mode mode() const override;

    void set_cursor_visibility(bool visible);
    bool cursor_visibility();

    void present_frame() override;
    double seconds() const override;

    /**
     * @brief The most frames a second to draw, or nought for as many as the
     *        machine can.
     *
     * Drawing more than the eye or the screen can use is heat and noise and
     * battery and nothing else: a town at a hundred and forty-four frames a
     * second costs twice what it costs at sixty and looks the same.
     *
     * @param unfocused the most while the window is not the one in front --
     *                  somebody reading something else does not need sixty.
     */
    void set_frame_limit(int fps, int unfocused = 20);

    /// Whether each frame waits for the screen to be ready for it.
    void set_vsync(bool on);

    /**
     * @brief How many times a second the screen the window is on redraws.
     *
     * The screen it is on now -- the one under the middle of the window, or
     * the one it fills -- not the system's first, so moving the window from
     * a laptop's screen to a monitor beside it gives the monitor's.
     */
    int refresh_rate() const;

    /**
     * @brief How large the interface is drawn: 1 lays it out in the screen's
     *        own pixels, 1.5 makes everything half as large again.
     *
     * The window is then that many times fewer units across, and everything
     * laid out in units -- the interface, the pointer -- comes out larger;
     * only what draws in pixels (the world) is untouched. Never so large that
     * the window would be fewer than `fewest_units_tall` units tall, which
     * is as small as the interface's panels still fit on.
     */
    void set_interface_scale(float scale, float fewest_units_tall = 640.0f);

    /// Screen pixels to one of the window's units.
    float pixels_per_unit() const;

    ref<input_handler_glfw> input_handler();

    /// The underlying GLFW window. Needed by anything that talks to GLFW
    /// directly, such as the imgui backend.
    GLFWwindow* handle() const;

private:
    ref<input_handler_glfw> m_input_handler;

    int m_frame_limit = 0;
    int m_unfocused_limit = 20;

    float m_interface_scale = 1.0f;
    float m_fewest_units_tall = 640.0f;
    float m_pixels_per_unit = 1.0f;

    /// The window's size in pixels and in units, and the pointer's scale,
    /// from what GLFW says of it now.
    void measure();

    /// Holds the frame back to its share of a second, if there is a limit.
    void pace(double frame_started);

    /// The screen the window is on: the one it fills, or the one under its
    /// middle. The system's first if it is somehow on none.
    GLFWmonitor* current_monitor() const;
};

} // namespace nle
