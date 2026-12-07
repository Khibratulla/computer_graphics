#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_WINDOWS_UTF8
#include <stb_image.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

const char* vertexSrc = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec2 aTexCoord;
layout (location = 2) in vec3 aNormal;
uniform mat4 model, view, projection;
uniform mat3 normalMatrix;
out vec2 TexCoord;
out vec3 FragPos, Normal;
void main() {
    FragPos = vec3(model * vec4(aPos, 1.0));
    Normal = normalMatrix * aNormal;
    TexCoord = aTexCoord;
    gl_Position = projection * view * vec4(FragPos, 1.0);
}
)";

const char* fragmentSrc = R"(
#version 330 core
struct Material {
    vec3 ambient;
    vec3 diffuse;
    vec3 specular;
    float shininess;
};
struct Light {
    vec3 position;
    vec3 ambient, diffuse, specular;
    float Kc, Kl, Kq;
};
in vec2 TexCoord;
in vec3 FragPos, Normal;
uniform Material material;
uniform Light light;
uniform sampler2D diffuseMap, specularMap;
uniform vec3 viewPos;
uniform bool useBlinn;
uniform int mapMode;
out vec4 FragColor;

float specularFactor(vec3 N, vec3 L, vec3 V, float shininess, bool blinn) {
    if (blinn) {
        vec3 sum = L + V;
        if (dot(sum, sum) < 1e-12) return 0.0;
        vec3 halfway = normalize(sum);
        return pow(max(dot(N, halfway), 0.0), shininess);
    }
    vec3 R = reflect(-L, N);
    return pow(max(dot(R, V), 0.0), shininess);
}

float attenuationAt(float d) {
    return 1.0 / (light.Kc + light.Kl * d + light.Kq * d * d);
}

vec3 specularMask(vec2 uv) {
    if (mapMode == 1) return vec3(1.0);
    vec3 mask = texture(specularMap, uv).rgb;
    return mapMode == 2 ? vec3(1.0) - mask : mask;
}

void main() {
    vec3 N = normalize(Normal);
    vec3 toLight = light.position - FragPos;
    float d = length(toLight);
    vec3 L = toLight / max(d, 1e-6);
    vec3 toView = viewPos - FragPos;
    vec3 V = toView / max(length(toView), 1e-6);
    float lambert = max(dot(N, L), 0.0);
    float spec = lambert > 0.0 ? specularFactor(N, L, V, material.shininess, useBlinn) : 0.0;

    vec3 albedo = texture(diffuseMap, TexCoord).rgb;
    vec3 ambient = light.ambient * material.ambient * albedo;
    vec3 diffuse = light.diffuse * material.diffuse * lambert * albedo;
    vec3 specular = light.specular * material.specular * spec * specularMask(TexCoord);
    float attenuation = attenuationAt(d);
    vec3 linearColor = (ambient + diffuse + specular) * attenuation;
    FragColor = vec4(pow(max(linearColor, vec3(0.0)), vec3(1.0 / 2.2)), 1.0);
}
)";

const char* lampVertexSrc = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
uniform mat4 mvp;
void main() { gl_Position = mvp * vec4(aPos, 1.0); }
)";

const char* lampFragmentSrc = R"(
#version 330 core
out vec4 FragColor;
void main() { FragColor = vec4(1.0); }
)";

struct Attenuation {
    const char* label;
    float Kc, Kl, Kq;
};

constexpr std::array<Attenuation, 4> attenuationPresets{{
    {"Default", 1.0f, 0.09f, 0.032f},
    {"7", 1.0f, 0.7f, 1.8f},
    {"20", 1.0f, 0.22f, 0.20f},
    {"100", 1.0f, 0.045f, 0.0075f}
}};

struct MaterialPreset {
    const char* name;
    float specular, shininess;
};

constexpr std::array<MaterialPreset, 4> materialPresets{{
    {"Default", 1.0f, 32.0f}, {"Rubber", 0.1f, 4.0f},
    {"Plastic", 0.6f, 32.0f}, {"Chrome", 1.0f, 128.0f}
}};

constexpr std::array<float, 9> cubeZ{0.0f, -3.0f, -8.0f, -13.0f, -18.0f, -23.0f, -29.0f, -34.0f, -40.0f};
const glm::vec3 worldUp(0.0f, 1.0f, 0.0f);
enum class View { Orbit, Distance, Grazing, Detail };
enum class MapMode { Normal, Disabled, Inverted };
constexpr const char* mapNames[] = {"ON", "OFF", "INVERTED"};
constexpr float detailTime = 1.65f;

struct Settings {
    bool blinn = true;
    bool paused = false;
    float shininess = 32.0f;
    float lightTime = detailTime;
    MapMode map = MapMode::Normal;
    View view = View::Orbit;
    int attenuation = 0;
    int material = 0;
};

struct Camera {
    glm::vec3 eye;
    glm::vec3 front;
    float fov;
    float yaw;
    float pitch;
    double lastX = 0;
    double lastY = 0;
    bool firstMouse = true;
};

struct AppState {
    Settings settings;
    Camera camera;
};

glm::vec3 lightPosition(float time) {
    return {2.0f * std::sin(0.7f * time), 1.0f + 0.5f * std::sin(0.4f * time),
            2.0f * std::cos(0.7f * time)};
}

Camera aimedCamera(const glm::vec3& eye, const glm::vec3& target, float fov) {
    const glm::vec3 front = glm::normalize(target - eye);
    return {eye, front, fov, glm::degrees(std::atan2(front.z, front.x)), glm::degrees(std::asin(front.y))};
}

Camera detailCamera(const glm::vec3& highlight) {
    const glm::vec3 L = glm::normalize(lightPosition(detailTime) - highlight);
    const glm::vec3 eye = highlight + 2.68f * glm::reflect(-L, worldUp);
    return aimedCamera(eye, {0.03f, -0.01f, 0.0f}, 41.0f);
}

Camera presetCamera(View view) {
    switch (view) {
        case View::Distance: return aimedCamera({25.0f, 18.0f, -11.5f}, {0.0f, 0.0f, -18.0f}, 44.0f);
        case View::Grazing: return aimedCamera({1.30f, 0.84f, -0.40f}, {0.0f, 0.24f, 0.0f}, 56.0f);
        case View::Detail: return detailCamera({0.39f, 0.5f, 0.01f});
        case View::Orbit: break;
    }
    return aimedCamera({3.6f, 2.75f, 4.7f}, {0.0f, 0.25f, -0.25f}, 36.0f);
}

AppState& appState(GLFWwindow* window) {
    return *static_cast<AppState*>(glfwGetWindowUserPointer(window));
}

void updateWindowTitle(GLFWwindow* window, const Settings& settings) {
    char title[224];
    std::snprintf(title, sizeof(title),
        "Week 14 Lab | B: %s | [ ]: %.1f | M: map %s | 0-3: attenuation %s | %s | F: %s",
        settings.blinn ? "Blinn-Phong" : "Phong", settings.shininess,
        mapNames[static_cast<int>(settings.map)], attenuationPresets[settings.attenuation].label,
        materialPresets[settings.material].name, settings.paused ? "Paused" : "Moving");
    glfwSetWindowTitle(window, title);
}

void keyCallback(GLFWwindow* window, int key, int, int action, int) {
    if (action != GLFW_PRESS) return;
    AppState& state = appState(window);
    Settings& settings = state.settings;
    switch (key) {
        case GLFW_KEY_B: settings.blinn = !settings.blinn; break;
        case GLFW_KEY_M: settings.map = static_cast<MapMode>((static_cast<int>(settings.map) + 1) % 3); break;
        case GLFW_KEY_F: settings.paused = !settings.paused; break;
        case GLFW_KEY_R: state.camera = presetCamera(settings.view); break;
        case GLFW_KEY_0:
            settings = Settings{};
            state.camera = presetCamera(settings.view);
            break;
        case GLFW_KEY_1:
        case GLFW_KEY_2:
        case GLFW_KEY_3:
            if (settings.view != View::Distance) {
                settings.view = View::Distance;
                state.camera = presetCamera(settings.view);
                settings.lightTime = 3.35f;
                settings.paused = true;
            }
            settings.attenuation = key - GLFW_KEY_0;
            break;
        case GLFW_KEY_4:
            settings = Settings{};
            settings.view = View::Grazing;
            settings.lightTime = 0.0f;
            settings.paused = true;
            settings.shininess = 8.0f;
            settings.map = MapMode::Disabled;
            state.camera = presetCamera(settings.view);
            break;
        case GLFW_KEY_5:
            settings = Settings{};
            settings.view = View::Detail;
            settings.paused = true;
            state.camera = presetCamera(settings.view);
            break;
        case GLFW_KEY_F1:
        case GLFW_KEY_F2:
        case GLFW_KEY_F3:
            settings.material = key - GLFW_KEY_F1 + 1;
            settings.shininess = materialPresets[settings.material].shininess;
            break;
        case GLFW_KEY_ESCAPE: glfwSetWindowShouldClose(window, GLFW_TRUE); break;
        default: return;
    }
    updateWindowTitle(window, settings);
}

float adjustShininess(float value, int direction, float dt) {
    return std::clamp(value * std::exp(direction * 1.5f * dt), 2.0f, 256.0f);
}

void mouseCallback(GLFWwindow* window, double x, double y) {
    Camera& camera = appState(window).camera;
    if (camera.firstMouse) {
        camera.lastX = x;
        camera.lastY = y;
        camera.firstMouse = false;
        return;
    }
    constexpr float sensitivity = 0.1f;
    camera.yaw = std::fmod(camera.yaw + static_cast<float>(x - camera.lastX) * sensitivity, 360.0f);
    camera.pitch = std::clamp(camera.pitch + static_cast<float>(camera.lastY - y) * sensitivity,
                              -89.0f, 89.0f);
    camera.lastX = x;
    camera.lastY = y;
    const float yaw = glm::radians(camera.yaw);
    const float pitch = glm::radians(camera.pitch);
    camera.front = glm::normalize(glm::vec3(std::cos(yaw) * std::cos(pitch), std::sin(pitch),
                                            std::sin(yaw) * std::cos(pitch)));
}

void scrollCallback(GLFWwindow* window, double, double y) {
    Camera& camera = appState(window).camera;
    camera.fov = std::clamp(camera.fov - static_cast<float>(y), 1.0f, 90.0f);
}

void processInput(GLFWwindow* window, Camera& camera, float dt) {
    float speed = 4.0f * dt;
    if (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
        glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS)
        speed *= 2.0f;
    const glm::vec3 right = glm::normalize(glm::cross(camera.front, worldUp));
    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) camera.eye += speed * camera.front;
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) camera.eye -= speed * camera.front;
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) camera.eye -= speed * right;
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) camera.eye += speed * right;
    if (glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS) camera.eye += speed * worldUp;
    if (glfwGetKey(window, GLFW_KEY_C) == GLFW_PRESS) camera.eye -= speed * worldUp;
}

std::filesystem::path assetDirectory(const char* executable) {
#ifdef _WIN32
    wchar_t path[32768];
    const DWORD length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    if (length > 0 && length < std::size(path))
        return std::filesystem::path(path).parent_path() / "assets";
#endif
    return std::filesystem::absolute(executable).parent_path() / "assets";
}

unsigned int compileShader(GLenum type, const char* src) {
    unsigned int shader = glCreateShader(type);
    glShaderSource(shader, 1, &src, nullptr);
    glCompileShader(shader);

    int ok;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(shader, 512, nullptr, log);
        std::cerr << "Shader compile error:\n" << log << std::endl;
    }
    if (!ok) { glDeleteShader(shader); return 0; }
    return shader;
}

unsigned int createProgram(const char* vsSrc, const char* fsSrc) {
    unsigned int vs = compileShader(GL_VERTEX_SHADER, vsSrc);
    unsigned int fs = compileShader(GL_FRAGMENT_SHADER, fsSrc);

    if (!vs || !fs) {
        glDeleteShader(vs);
        glDeleteShader(fs);
        return 0;
    }

    unsigned int program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);

    int ok;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetProgramInfoLog(program, 512, nullptr, log);
        std::cerr << "Program link error:\n" << log << std::endl;
    }

    glDeleteShader(vs);
    glDeleteShader(fs);
    if (!ok) { glDeleteProgram(program); return 0; }
    return program;
}

const float vertices[] = {
    // front +Z (position XYZ, UV, normal XYZ)
    -0.5f, -0.5f,  0.5f,  0.0f,  0.0f,  0.0f, 0.0f, 1.0f,
     0.5f, -0.5f,  0.5f,  1.0f,  0.0f,  0.0f, 0.0f, 1.0f,
     0.5f,  0.5f,  0.5f,  1.0f,  1.0f,  0.0f, 0.0f, 1.0f,
    -0.5f, -0.5f,  0.5f,  0.0f,  0.0f,  0.0f, 0.0f, 1.0f,
     0.5f,  0.5f,  0.5f,  1.0f,  1.0f,  0.0f, 0.0f, 1.0f,
    -0.5f,  0.5f,  0.5f,  0.0f,  1.0f,  0.0f, 0.0f, 1.0f,
    // back -Z (position XYZ, UV, normal XYZ)
     0.5f, -0.5f, -0.5f,  0.0f,  0.0f,  0.0f, 0.0f, -1.0f,
    -0.5f, -0.5f, -0.5f,  1.0f,  0.0f,  0.0f, 0.0f, -1.0f,
    -0.5f,  0.5f, -0.5f,  1.0f,  1.0f,  0.0f, 0.0f, -1.0f,
     0.5f, -0.5f, -0.5f,  0.0f,  0.0f,  0.0f, 0.0f, -1.0f,
    -0.5f,  0.5f, -0.5f,  1.0f,  1.0f,  0.0f, 0.0f, -1.0f,
     0.5f,  0.5f, -0.5f,  0.0f,  1.0f,  0.0f, 0.0f, -1.0f,
    // left -X (position XYZ, UV, normal XYZ)
    -0.5f, -0.5f, -0.5f,  0.0f,  0.0f,  -1.0f, 0.0f, 0.0f,
    -0.5f, -0.5f,  0.5f,  1.0f,  0.0f,  -1.0f, 0.0f, 0.0f,
    -0.5f,  0.5f,  0.5f,  1.0f,  1.0f,  -1.0f, 0.0f, 0.0f,
    -0.5f, -0.5f, -0.5f,  0.0f,  0.0f,  -1.0f, 0.0f, 0.0f,
    -0.5f,  0.5f,  0.5f,  1.0f,  1.0f,  -1.0f, 0.0f, 0.0f,
    -0.5f,  0.5f, -0.5f,  0.0f,  1.0f,  -1.0f, 0.0f, 0.0f,
    // right +X (position XYZ, UV, normal XYZ)
     0.5f, -0.5f,  0.5f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f,
     0.5f, -0.5f, -0.5f,  1.0f,  0.0f,  1.0f, 0.0f, 0.0f,
     0.5f,  0.5f, -0.5f,  1.0f,  1.0f,  1.0f, 0.0f, 0.0f,
     0.5f, -0.5f,  0.5f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f,
     0.5f,  0.5f, -0.5f,  1.0f,  1.0f,  1.0f, 0.0f, 0.0f,
     0.5f,  0.5f,  0.5f,  0.0f,  1.0f,  1.0f, 0.0f, 0.0f,
    // bottom -Y (position XYZ, UV, normal XYZ)
    -0.5f, -0.5f, -0.5f,  0.0f,  0.0f,  0.0f, -1.0f, 0.0f,
     0.5f, -0.5f, -0.5f,  1.0f,  0.0f,  0.0f, -1.0f, 0.0f,
     0.5f, -0.5f,  0.5f,  1.0f,  1.0f,  0.0f, -1.0f, 0.0f,
    -0.5f, -0.5f, -0.5f,  0.0f,  0.0f,  0.0f, -1.0f, 0.0f,
     0.5f, -0.5f,  0.5f,  1.0f,  1.0f,  0.0f, -1.0f, 0.0f,
    -0.5f, -0.5f,  0.5f,  0.0f,  1.0f,  0.0f, -1.0f, 0.0f,
    // top +Y (position XYZ, UV, normal XYZ)
    -0.5f,  0.5f,  0.5f,  0.0f,  0.0f,  0.0f, 1.0f, 0.0f,
     0.5f,  0.5f,  0.5f,  1.0f,  0.0f,  0.0f, 1.0f, 0.0f,
     0.5f,  0.5f, -0.5f,  1.0f,  1.0f,  0.0f, 1.0f, 0.0f,
    -0.5f,  0.5f,  0.5f,  0.0f,  0.0f,  0.0f, 1.0f, 0.0f,
     0.5f,  0.5f, -0.5f,  1.0f,  1.0f,  0.0f, 1.0f, 0.0f,
    -0.5f,  0.5f, -0.5f,  0.0f,  1.0f,  0.0f, 1.0f, 0.0f,
};
static_assert(sizeof(vertices) / sizeof(float) == 36 * 8);

GLuint loadTexture(const std::filesystem::path& path, bool specularMap) {
    stbi_set_flip_vertically_on_load(true);
    int width, height, sourceChannels;
    const std::string filename = path.u8string();
    const int channels = STBI_rgb;
    unsigned char* data = stbi_load(filename.c_str(), &width, &height, &sourceChannels, channels);
    if (!data) throw std::runtime_error("Cannot load " + filename + ": " + stbi_failure_reason());

    GLuint id;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, specularMap ? GL_RGB8 : GL_SRGB8, width, height, 0,
                 GL_RGB, GL_UNSIGNED_BYTE, data);
    glGenerateMipmap(GL_TEXTURE_2D);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    stbi_image_free(data);
    return id;
}

struct Scene {
    GLuint surface, lampProgram, vao, vbo, diffuseMap, specularMap;

    explicit Scene(const std::filesystem::path& assets) {
        surface = createProgram(vertexSrc, fragmentSrc);
        lampProgram = createProgram(lampVertexSrc, lampFragmentSrc);
        if (!surface || !lampProgram) throw std::runtime_error("Cannot create shaders");
        diffuseMap = loadTexture(assets / "container.png", false);
        specularMap = loadTexture(assets / "container_specular.png", true);

        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &vbo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), nullptr);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float),
                              reinterpret_cast<void*>(3 * sizeof(float)));
        glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float),
                              reinterpret_cast<void*>(5 * sizeof(float)));
        for (GLuint attribute = 0; attribute < 3; ++attribute) glEnableVertexAttribArray(attribute);

        glUseProgram(surface);
        glUniform1i(glGetUniformLocation(surface, "diffuseMap"), 0);
        glUniform1i(glGetUniformLocation(surface, "specularMap"), 1);
        glUniform3f(glGetUniformLocation(surface, "material.ambient"), 1.0f, 1.0f, 1.0f);
        glUniform3f(glGetUniformLocation(surface, "material.diffuse"), 1.0f, 1.0f, 1.0f);
        glUniform3f(glGetUniformLocation(surface, "light.ambient"), 0.2f, 0.2f, 0.2f);
        glUniform3f(glGetUniformLocation(surface, "light.diffuse"), 0.8f, 0.8f, 0.8f);
        glUniform3f(glGetUniformLocation(surface, "light.specular"), 1.0f, 1.0f, 1.0f);
    }

    ~Scene() {
        glDeleteVertexArrays(1, &vao);
        glDeleteBuffers(1, &vbo);
        glDeleteTextures(1, &diffuseMap);
        glDeleteTextures(1, &specularMap);
        glDeleteProgram(surface);
        glDeleteProgram(lampProgram);
    }

    void render(int width, int height, const AppState& state) const {
        const Camera& camera = state.camera;
        const Settings& settings = state.settings;
        glViewport(0, 0, width, height);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        const glm::mat4 view = glm::lookAt(camera.eye, camera.eye + camera.front, worldUp);
        const glm::mat4 projection = glm::perspective(glm::radians(camera.fov),
            static_cast<float>(width) / static_cast<float>(height), 0.05f, 100.0f);
        const glm::vec3 lamp = lightPosition(settings.lightTime);
        const Attenuation& coefficients = attenuationPresets[settings.attenuation];
        const float specular = materialPresets[settings.material].specular;

        glBindVertexArray(vao);
        glUseProgram(surface);
        glUniformMatrix4fv(glGetUniformLocation(surface, "view"), 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(glGetUniformLocation(surface, "projection"), 1, GL_FALSE, glm::value_ptr(projection));
        glUniform3fv(glGetUniformLocation(surface, "viewPos"), 1, glm::value_ptr(camera.eye));
        glUniform3fv(glGetUniformLocation(surface, "light.position"), 1, glm::value_ptr(lamp));
        glUniform1f(glGetUniformLocation(surface, "light.Kc"), coefficients.Kc);
        glUniform1f(glGetUniformLocation(surface, "light.Kl"), coefficients.Kl);
        glUniform1f(glGetUniformLocation(surface, "light.Kq"), coefficients.Kq);
        glUniform3f(glGetUniformLocation(surface, "material.specular"), specular, specular, specular);
        glUniform1f(glGetUniformLocation(surface, "material.shininess"), settings.shininess);
        glUniform1i(glGetUniformLocation(surface, "useBlinn"), settings.blinn);
        glUniform1i(glGetUniformLocation(surface, "mapMode"), static_cast<int>(settings.map));
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, diffuseMap);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, specularMap);

        const GLint modelLocation = glGetUniformLocation(surface, "model");
        const GLint normalLocation = glGetUniformLocation(surface, "normalMatrix");
        for (float z : cubeZ) {
            const glm::mat4 model = glm::translate(glm::mat4(1.0f), {0.0f, 0.0f, z});
            const glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(model)));
            glUniformMatrix4fv(modelLocation, 1, GL_FALSE, glm::value_ptr(model));
            glUniformMatrix3fv(normalLocation, 1, GL_FALSE, glm::value_ptr(normalMatrix));
            glDrawArrays(GL_TRIANGLES, 0, 36);
        }

        glUseProgram(lampProgram);
        const glm::mat4 lampModel = glm::scale(glm::translate(glm::mat4(1.0f), lamp), glm::vec3(0.12f));
        const glm::mat4 mvp = projection * view * lampModel;
        glUniformMatrix4fv(glGetUniformLocation(lampProgram, "mvp"), 1, GL_FALSE, glm::value_ptr(mvp));
        glDrawArrays(GL_TRIANGLES, 0, 36);
    }
};

void readFrame(int width, int height, std::vector<unsigned char>& pixels) {
    pixels.resize(static_cast<std::size_t>(width) * height * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    if (glGetError() != GL_NO_ERROR) throw std::runtime_error("OpenGL capture failed");
}

void savePpm(const std::filesystem::path& path, int width, int height, const std::vector<unsigned char>& pixels) {
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << width << ' ' << height << "\n255\n";
    for (int y = height - 1; y >= 0; --y)
        out.write(reinterpret_cast<const char*>(pixels.data() + static_cast<std::size_t>(y) * width * 3), width * 3);
    if (!out) throw std::runtime_error("Cannot save " + path.u8string());
}

void captureScreenshots(GLFWwindow* window, const Scene& scene, const std::filesystem::path& directory,
                        int width, int height) {
    std::filesystem::create_directories(directory);
    std::vector<unsigned char> pixels;
    AppState& state = appState(window);
    const auto press = [&](int key) { keyCallback(window, key, 0, GLFW_PRESS, 0); };
    const auto save = [&](const char* name) {
        scene.render(width, height, state);
        readFrame(width, height, pixels);
        savePpm(directory / (std::string(name) + ".ppm"), width, height, pixels);
    };

    press(GLFW_KEY_5);
    save("01-basic");
    press(GLFW_KEY_M);
    save("10-no-specmap");
    press(GLFW_KEY_M);
    save("11-inverted-specmap");

    press(GLFW_KEY_4);
    press(GLFW_KEY_B);
    save("02-phong");
    press(GLFW_KEY_B);
    save("03-blinn");

    press(GLFW_KEY_5);
    state.camera = detailCamera({0.455f, 0.5f, 0.02f});
    state.settings.shininess = 2.0f;
    save("04-shin-2");
    state.settings.shininess = 32.0f;
    save("05-shin-32");
    state.settings.shininess = 256.0f;
    save("06-shin-256");

    press(GLFW_KEY_0);
    state.camera = aimedCamera({3.1f, 3.2f, 3.6f}, {0.10f, 0.48f, 0.28f}, 37.0f);
    state.settings.map = MapMode::Disabled;
    state.settings.shininess = 24.0f;
    state.settings.lightTime = 4.25f;
    save("07-light-1");
    state.settings.lightTime = 5.62f;
    save("07-light-2");
    state.settings.lightTime = 6.95f;
    save("07-light-3");

    press(GLFW_KEY_0);
    press(GLFW_KEY_1);
    save("08-att-7");
    press(GLFW_KEY_2);
    save("att-20");
    press(GLFW_KEY_3);
    save("09-att-100");
}

int run(GLFWwindow* window, const std::filesystem::path& assets, const std::filesystem::path& captures) {
    Scene scene(assets);
    AppState state{Settings{}, presetCamera(View::Orbit)};
    glfwSetWindowUserPointer(window, &state);
    updateWindowTitle(window, state.settings);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glClearColor(0.047f, 0.063f, 0.092f, 1.0f);

    int width, height;
    if (!captures.empty()) {
        glfwGetFramebufferSize(window, &width, &height);
        if (width <= 0 || height <= 0) throw std::runtime_error("Invalid framebuffer size");
        captureScreenshots(window, scene, captures, width, height);
        return 0;
    }

    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    glfwSetCursorPosCallback(window, mouseCallback);
    glfwSetScrollCallback(window, scrollCallback);
    glfwSetKeyCallback(window, keyCallback);
    glfwSetWindowFocusCallback(window, [](GLFWwindow* w, int) { appState(w).camera.firstMouse = true; });
    glfwSwapInterval(1);
    double lastTime = glfwGetTime();
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        const double now = glfwGetTime();
        const float elapsed = static_cast<float>(now - lastTime);
        const float dt = std::min(elapsed, 0.05f);
        lastTime = now;
        processInput(window, state.camera, dt);
        const int increase = glfwGetKey(window, GLFW_KEY_RIGHT_BRACKET) == GLFW_PRESS;
        const int decrease = glfwGetKey(window, GLFW_KEY_LEFT_BRACKET) == GLFW_PRESS;
        const float shininess = adjustShininess(state.settings.shininess, increase - decrease, dt);
        if (shininess != state.settings.shininess) {
            state.settings.shininess = shininess;
            updateWindowTitle(window, state.settings);
        }
        if (!state.settings.paused) state.settings.lightTime += elapsed;
        glfwGetFramebufferSize(window, &width, &height);
        if (width == 0 || height == 0) {
            glfwWaitEventsTimeout(0.1);
            continue;
        }
        scene.render(width, height, state);
        glfwSwapBuffers(window);
    }
    glfwSetWindowUserPointer(window, nullptr);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    const bool capture = argc == 3 && std::string(argv[1]) == "--capture";
    if (argc != 1 && !capture) {
        std::cerr << "Usage: week14 [--capture DIRECTORY]\n";
        return 1;
    }

    glfwSetErrorCallback([](int, const char* message) { std::cerr << "GLFW: " << message << '\n'; });
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_SAMPLES, 4);
    if (capture) glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* window = glfwCreateWindow(1280, 720, "Week 14 Lab", nullptr, nullptr);
    if (!window) {
        glfwTerminate();
        return 1;
    }

    int result = 1;
    glfwMakeContextCurrent(window);
    if (gladLoadGL(glfwGetProcAddress)) {
        try {
            const std::filesystem::path captures = capture ? std::filesystem::path(argv[2]) : std::filesystem::path{};
            result = run(window, assetDirectory(argv[0]), captures);
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
        }
    } else {
        std::cerr << "Cannot load OpenGL 3.3\n";
    }
    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}
