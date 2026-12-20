#include <vulkan/vulkan.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <imgui_internal.h>
#include <backends/imgui_impl_vulkan.h>
#include <map>
#include <filesystem>
#include <tuple>
#include "../source/application.cpp"

std::map<ImGuiID, ImRect> rectangles;
std::map<std::string, ImRect> controls;

void ImGuiTestEngineHook_ItemAdd(ImGuiContext*, ImGuiID id, const ImRect& rect, const ImGuiLastItemData*) { rectangles[id] = rect; }
void ImGuiTestEngineHook_ItemInfo(ImGuiContext*, ImGuiID id, const char* label, ImGuiItemStatusFlags) { controls[label] = rectangles[id]; }
void ImGuiTestEngineHook_Log(ImGuiContext*, const char*, ...) {}
const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext*, ImGuiID) { return ""; }

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

int main() {
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
    require(glfwInit(), "GLFW failed");
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    auto* window = glfwCreateWindow(1280,720,"Lab 4 - render test",nullptr,nullptr);
    require(window, "Window failed");
    ImGui::CreateContext();
    GImGui->TestEngineHookItems = true;
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {1280,720};
    io.DeltaTime = 1.0f/60;
    require(graphics::internal::initialize(window),"Vulkan failed");
    require(application::initialize(),"Application failed");
    int result = 0;
    double time = 0;
    auto frame = [&] {
        glfwPollEvents();
        int width,height,fw,fh;
        glfwGetWindowSize(window,&width,&height);
        glfwGetFramebufferSize(window,&fw,&fh);
        io.DisplaySize = {float(width),float(height)};
        io.DisplayFramebufferScale = {float(fw)/width,float(fh)/height};
        ImGui_ImplVulkan_NewFrame();
        ImGui::NewFrame();
        time += 1.0/60;
        application::update(time);
        ImGui::Render();
        auto fd = graphics::internal::prepare();
        require(fd.command_buffer,"Acquire failed");
        application::render(fd);
        graphics::internal::submitAndPresent();
    };
    auto click = [&](const char* label, float fraction=0.15f) {
        auto* windowPanel=ImGui::FindWindowByName("Lab 4 - Shadow mapping");
        auto id=windowPanel->GetID(label);
        require(controls.contains(label)||rectangles.contains(id),label);
        auto rect=controls.contains(label)?controls.at(label):rectangles.at(id);
        auto* panel=ImGui::FindWindowByName("Lab 4 - Shadow mapping");
        if (rect.Min.y<panel->Pos.y+40 || rect.Max.y>panel->Pos.y+panel->Size.y-25) {
            ImGui::SetScrollY(panel,panel->Scroll.y+rect.Min.y-panel->Pos.y-55);
            frame(); frame();
            rect=controls.contains(label)?controls.at(label):rectangles.at(id);
        }
        io.AddMousePosEvent(rect.Min.x+(rect.Max.x-rect.Min.x)*fraction,(rect.Min.y+rect.Max.y)/2);
        frame();
        io.AddMouseButtonEvent(0,true); frame();
        io.AddMouseButtonEvent(0,false); frame();
    };
    auto capture=[&](const char* name) {
        graphics::internal::saveScreenshot(name); frame();
    };
    auto read = [](const char* path) {
        std::ifstream input(path, std::ios::binary);
        std::string magic;
        int width = 0, height = 0, max = 0;
        input >> magic >> width >> height >> max;
        input.get();
        require(magic == "P6" && width > 0 && height > 0 && max == 255, "Invalid capture");
        std::vector<unsigned char> pixels(size_t(width) * height * 3);
        input.read(reinterpret_cast<char*>(pixels.data()), pixels.size());
        require(bool(input), "Cannot read capture");
        return std::tuple{width, height, pixels};
    };
    // Compare only the scene. The controls themselves change between captures.
    auto compare = [&](const char* brighter, const char* darker) {
        const auto [width, height, a] = read(brighter);
        const auto [bw, bh, b] = read(darker);
        require(width == bw && height == bh, "Image dimensions changed");
        int darkened = 0;
        int brightened = 0;
        for (int y = height / 8; y < 7 * height / 8; ++y) {
            for (int x = width * 2 / 5; x < width; ++x) {
                const auto index = (size_t(y) * width + x) * 3;
                const int delta = int(a[index]) + int(a[index + 1]) + int(a[index + 2])
                               - int(b[index]) - int(b[index + 1]) - int(b[index + 2]);
                darkened += delta > 12;
                brightened += delta < -12;
            }
        }
        return std::pair{darkened, brightened};
    };
    try {
        using namespace application;
        std::filesystem::create_directories("screenshots");
        animate = false;
        effectTime = 2;
        frame(); frame(); frame();
        capture("screenshots/shadows-both.ppm");
        click("Spot shadow");
        require(!useSpotShadow && useSunShadow, "Spot shadow checkbox");
        capture("screenshots/shadow-directional.ppm");
        click("Directional shadow");
        require(!useSunShadow && !useSpotShadow, "Directional shadow checkbox");
        capture("screenshots/shadows-disabled.ppm");
        click("Spot shadow");
        capture("screenshots/shadow-spot.ppm");

        auto checkShadow = [&](const char* withShadow, const char* label) {
            const auto [darkened, brightened] = compare("screenshots/shadows-disabled.ppm", withShadow);
            require(darkened > 500 && brightened == 0, label);
            return darkened;
        };
        const int sunPixels = checkShadow("screenshots/shadow-directional.ppm", "Directional shadow has no visible footprint");
        const int spotPixels = checkShadow("screenshots/shadow-spot.ppm", "Spot shadow has no visible footprint");
        const int bothPixels = checkShadow("screenshots/shadows-both.ppm", "Combined shadows have no visible footprint");
        require(bothPixels > sunPixels && bothPixels > spotPixels, "The two maps must darken distinct scene areas");

        click("Directional shadow");
        click("Soft edges (3x3 PCF)");
        require(!softShadows, "PCF checkbox");
        capture("screenshots/shadows-hard.ppm");
        const auto [softDarker, hardDarker] =
            compare("screenshots/shadows-hard.ppm", "screenshots/shadows-both.ppm");
        require(softDarker + hardDarker > 15, "PCF must change pixels around the shadow edge");

        useSunShadow = false;
        spotLights.push_back(SpotLight{{2, 4, 1}, {-2, -4, -1}, {1, 0.55f, 0.3f}, 55});
        capture("screenshots/spot-first.ppm");
        shadowSpot = 1;
        capture("screenshots/spot-second.ppm");
        const auto [firstDarker, secondDarker] =
            compare("screenshots/spot-second.ppm", "screenshots/spot-first.ppm");
        require(firstDarker > 500 && secondDarker > 500, "Changing the caster must move the spot shadow");

        spotLights.clear();
        capture("screenshots/no-spot-selected.ppm");
        useSpotShadow = false;
        capture("screenshots/no-spot-disabled.ppm");
        const auto [emptyDarker, disabledDarker] =
            compare("screenshots/no-spot-selected.ppm", "screenshots/no-spot-disabled.ppm");
        require(emptyDarker == 0 && disabledDarker == 0, "An empty list must not apply the spotlight map");

        click("Reset scene");
        require(useSunShadow && useSpotShadow && softShadows && shadowSpot == 0 && spotLights.size() == 1,
                "Reset must restore the shadow settings");
        direction = glm::vec3(0);
        spotLights[0].direction = {0, -1, 0};
        spotLights[0].outerAngle = 0;
        spotLights[0].innerAngle = 0;
        showLights = true;
        for (const auto size : {glm::ivec2(640, 480), glm::ivec2(1400, 800), glm::ivec2(1280, 720)}) {
            glfwSetWindowSize(window, size.x, size.y);
            glfwPollEvents();
            int width, height;
            glfwGetFramebufferSize(window, &width, &height);
            graphics::internal::resize(width, height);
            frame(); frame();
        }
        std::cout << "Shadow pixels (directional, spot, combined): " << sunPixels << ", "
                  << spotPixels << ", " << bothPixels << '\n';
        std::cout << "Comparison sampling, independent switches, PCF, caster selection, empty list, reset and resize: passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        result = 1;
    }
    application::shutdown(); graphics::internal::shutdown(); ImGui::DestroyContext(); glfwDestroyWindow(window); glfwTerminate();
    return result;
}
