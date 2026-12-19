/**
 * @file input_handler_glfw.h
 * @author Hasan Karaman (hk@hasankaraman.dev)
 * @brief 
 * @version 0.1
 * @date 2024-08-19
 * 
 * @copyright Copyright (c) 2024
 * 
 */

#pragma once

#include "input_handler.hpp"
#include "keys.h"

#include <GLFW/glfw3.h>

namespace nle
{

class input_handler_glfw : public input_handler<GLFWwindow*>
{
public:
    /// The keys, by name. See keys.h.
    using key = ::nle::key;

    input_handler_glfw(GLFWwindow *handle);
    
    void poll_mouse_input() override;

    void poll_keyboard_input() override;

    /// How many of the window's units one of GLFW's cursor points is: the
    /// pointer is reported in units, as everything is laid out in.
    void set_units_per_point(float scale);

    float units_per_point() const;

    gamepad pad() const override;

private:
    float m_units_per_point = 1.0f;
};

} // namespace nle
