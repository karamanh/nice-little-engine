#include "imgui_layer.h"

#include "../core/utils.h"

// From the system imgui, which is also the one linked. See the note in
// CMakeLists.txt about vendor/imgui.
#include <imgui.h>
#include <imgui_internal.h>
#ifdef NLE_SDL_WINDOW
#include <backends/imgui_impl_sdl2.h>
#else
#include <backends/imgui_impl_glfw.h>
#endif
#include <backends/imgui_impl_opengl3.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>

namespace nle
{

imgui_layer::imgui_layer(ref<platform_window> window, unsigned int glsl_version)
    : m_window(window)
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

#ifdef NLE_SDL_WINDOW
    (void)glsl_version;

    ImGui_ImplSDL2_InitForOpenGL(m_window->handle(), SDL_GL_GetCurrentContext());
    ImGui_ImplOpenGL3_Init("#version 300 es");

    // Keys, text and the wheel as SDL says them. Not the pointer: that is
    // whatever the game made of the fingers, and is given in begin_frame().
    m_window->on_event() = [](const SDL_Event& event) {
        switch(event.type)
        {
            case SDL_MOUSEMOTION:
            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP:
            case SDL_FINGERDOWN:
            case SDL_FINGERUP:
            case SDL_FINGERMOTION:
                return;

            default:
                ImGui_ImplSDL2_ProcessEvent(&event);
        }
    };
#else
    // imgui installs its own GLFW callbacks and chains to any already there,
    // which is what lets it see input without the engine forwarding anything.
    ImGui_ImplGlfw_InitForOpenGL(m_window ? m_window->handle() : nullptr, true);

    const std::string version = "#version " + std::to_string(glsl_version);
    ImGui_ImplOpenGL3_Init(version.c_str());
#endif

    ImGui::StyleColorsDark();
}

imgui_layer::~imgui_layer()
{
    ImGui_ImplOpenGL3_Shutdown();
#ifdef NLE_SDL_WINDOW
    m_window->on_event() = nullptr;
    ImGui_ImplSDL2_Shutdown();
#else
    ImGui_ImplGlfw_Shutdown();
#endif
    ImGui::DestroyContext();
}

void imgui_layer::begin_frame()
{
    if(m_frame_open)
    {
        return;
    }

    ImGui_ImplOpenGL3_NewFrame();
#ifdef NLE_SDL_WINDOW
    ImGui_ImplSDL2_NewFrame();

    // Laid out in the window's units and drawn in the screen's pixels. The
    // units are a whole number each way and the pixels per unit are not, and
    // the backend cuts the units times the scale down to whole pixels for its
    // viewport -- so a width that rounded down came out a pixel short of the
    // screen, a line down the right-hand edge that nothing was drawn on (on
    // an unfolded phone, where the sum happens to fall that way). Scaled each
    // way to land on the screen's own edges instead, and half a pixel over,
    // so cutting it down cannot lose the last one; the two differ by a hair.
    ImGuiIO& io = ImGui::GetIO();
    const float wide = static_cast<float>(std::max(m_window->width(), 1));
    const float tall = static_cast<float>(std::max(m_window->height(), 1));

    io.DisplaySize = ImVec2(wide, tall);
    io.DisplayFramebufferScale = ImVec2((static_cast<float>(m_window->drawable_width()) + 0.5f) / wide,
                                        (static_cast<float>(m_window->drawable_height()) + 0.5f) / tall);

    const auto input = m_window->input_handler();

    io.AddMouseSourceEvent(input->touched() ? ImGuiMouseSource_TouchScreen : ImGuiMouseSource_Mouse);
    io.AddMousePosEvent(static_cast<float>(input->pointer_x()), static_cast<float>(input->pointer_y()));

    for(int button = 0; button < 3; ++button)
    {
        io.AddMouseButtonEvent(button, input->pointer_down(button));
    }
#else
    ImGui_ImplGlfw_NewFrame();

    // The backend sizes everything by the window's points. Laid out in the
    // window's units instead, when the interface is scaled: the display that
    // many units, drawn onto the pixels, and the pointer in units too --
    // each place it is reported scaled once, as it waits in the queue.
    if(m_window && m_window->width() > 0 && m_window->height() > 0)
    {
        ImGuiIO& io = ImGui::GetIO();
        const float wide = static_cast<float>(m_window->width());
        const float tall = static_cast<float>(m_window->height());
        const float points_to_units = m_window->input_handler()->units_per_point();

        io.DisplaySize = ImVec2(wide, tall);
        io.DisplayFramebufferScale = ImVec2(static_cast<float>(m_window->drawable_width()) / wide,
                                            static_cast<float>(m_window->drawable_height()) / tall);

        static ImU32 scaled_through = 0;
        ImGuiContext& context = *ImGui::GetCurrentContext();

        for(ImGuiInputEvent& event : context.InputEventsQueue)
        {
            if(event.EventId <= scaled_through)
            {
                continue;
            }

            scaled_through = event.EventId;

            if(event.Type == ImGuiInputEventType_MousePos && event.MousePos.PosX > -FLT_MAX * 0.5f
               && event.MousePos.PosY > -FLT_MAX * 0.5f)
            {
                event.MousePos.PosX *= points_to_units;
                event.MousePos.PosY *= points_to_units;
            }
        }
    }
#endif
    ImGui::NewFrame();

#ifdef NLE_SDL_WINDOW
    // The letters this frame has for whatever is being typed into: counted
    // now, since the field takes them as it is drawn.
    m_typing_offered = ImGui::GetIO().InputQueueCharacters.Size;
#endif

    m_frame_open = true;
}

void imgui_layer::end_frame()
{
    if(!m_frame_open)
    {
        return;
    }

    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

#ifdef NLE_SDL_WINDOW
    // The phone's keyboard, for as long as something is being typed into.
    const bool typing = ImGui::GetIO().WantTextInput;

    // And whether what is typed into changed while it was up: another
    // field, or a press that may have moved the caret. See
    // take_typing_moved.
    const unsigned int into = typing ? ImGui::GetActiveID() : 0;

    int length = -1;

    if(typing)
    {
        if(const ImGuiInputTextState* field = ImGui::GetInputTextState(into))
        {
            length = field->CurLenW;
        }
    }

    if(typing && SDL_IsTextInputActive())
    {
        // Another field, or a press that may have moved the caret.
        if(into != m_typing_into || ImGui::GetIO().MouseClicked[0])
        {
            m_typing_moved = true;
        }

        // Or letters it was offered and did not take: full, or of a kind
        // it does not hold. (Typed over a selection, too, which is rare
        // and costs nothing but the keyboard starting its word again.)
        else if(m_typing_offered > 0 && m_typing_length >= 0 && length >= 0
                && length - m_typing_length < m_typing_offered)
        {
            m_typing_moved = true;
        }
    }

    m_typing_into = into;
    m_typing_length = length;
    m_typing_offered = 0;

    if(typing && !SDL_IsTextInputActive())
    {
        SDL_StartTextInput();
    }
    else if(!typing && SDL_IsTextInputActive())
    {
        SDL_StopTextInput();
    }
#endif

    m_frame_open = false;
}

bool imgui_layer::take_typing_moved()
{
    const bool moved = m_typing_moved;
    m_typing_moved = false;
    return moved;
}

void imgui_layer::set_layout_file(const std::string& path)
{
    m_layout_file = path;

    // imgui holds the pointer rather than copying it, which is why the string
    // is a member: handing it a temporary is a use-after-free that shows up
    // as a corrupted layout file much later.
    ImGui::GetIO().IniFilename = m_layout_file.empty() ? nullptr : m_layout_file.c_str();
}

void imgui_layer::rebuild_fonts()
{
    // The backend makes its objects again, font texture included, on the
    // next new frame once they are gone.
    ImGui_ImplOpenGL3_DestroyDeviceObjects();
}

bool imgui_layer::frame_open() const
{
    return m_frame_open;
}

bool imgui_layer::wants_mouse() const
{
    return ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantCaptureMouse;
}

bool imgui_layer::wants_keyboard() const
{
    return ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantCaptureKeyboard;
}

bool imgui_layer::wants_text() const
{
    return ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantTextInput;
}

} // namespace nle
