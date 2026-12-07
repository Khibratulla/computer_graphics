#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <fcntl.h>
#include <io.h>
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
    sampler2D diffuseMap;
    sampler2D specularMap;
    vec3 specular;
    float shininess;
};
struct Light {
    vec3 position, direction;
    vec3 ambient, diffuse, specular;
    float constant, linear, quadratic;
    float cutOff, outerCutOff;
};
in vec2 TexCoord;
in vec3 FragPos, Normal;
uniform Material material;
uniform Light light;
uniform vec3 viewPos;
uniform bool useBlinn, useSpecularMap, useAttenuation, useSpotlight;
out vec4 FragColor;

float specularFactor(vec3 N, vec3 L, vec3 V, float shininess, bool blinn) {
    if (blinn) {
        vec3 sum = L + V;
        if (dot(sum, sum) < 1e-12) return 0.0;
        vec3 halfway = normalize(sum);
        return pow(max(dot(N, halfway), 0.0), shininess);
    }
    vec3 reflected = reflect(-L, N);
    return pow(max(dot(reflected, V), 0.0), shininess);
}

float attenuationAt(float d) {
    return 1.0 / (light.constant + light.linear * d + light.quadratic * d * d);
}

float coneIntensity(float theta) {
    float epsilon = light.cutOff - light.outerCutOff;
    return clamp((theta - light.outerCutOff) / epsilon, 0.0, 1.0);
}

void main() {
    vec3 N = normalize(Normal);
    vec3 toLight = light.position - FragPos;
    float d = length(toLight);
    vec3 L = toLight / max(d, 1e-6);
    vec3 toView = viewPos - FragPos;
    vec3 V = toView / max(length(toView), 1e-6);
    vec3 albedo = texture(material.diffuseMap, TexCoord).rgb;
    float mask = useSpecularMap ? texture(material.specularMap, TexCoord).r : 1.0;
    float lambert = max(dot(N, L), 0.0);
    float spec = lambert > 0.0 ? specularFactor(N, L, V, material.shininess, useBlinn) : 0.0;

    vec3 ambient = albedo * light.ambient;
    vec3 diffuse = albedo * light.diffuse * lambert;
    vec3 specular = material.specular * light.specular * (mask * spec);
    if (useSpotlight) {
        float intensity = coneIntensity(dot(L, normalize(-light.direction)));
        diffuse *= intensity;
        specular *= intensity;
    }
    float attenuation = useAttenuation ? attenuationAt(d) : 1.0;
    vec3 linearColor = (ambient + diffuse + specular) * attenuation;
    FragColor = vec4(pow(max(linearColor, vec3(0.0)), vec3(1.0 / 2.2)), 1.0);
}
)";

const char* flatVertexSrc = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
uniform mat4 mvp;
void main() { gl_Position = mvp * vec4(aPos, 1.0); }
)";

const char* flatFragmentSrc = R"(
#version 330 core
uniform vec3 color;
out vec4 FragColor;
void main() { FragColor = vec4(color, 1.0); }
)";

struct MaterialPreset {
    float shininess;
    glm::vec3 specular;
};

const std::array<MaterialPreset, 5> materials{{
    {4.0f, glm::vec3(0.1f)}, {16.0f, glm::vec3(0.3f)}, {32.0f, glm::vec3(0.6f)},
    {128.0f, glm::vec3(0.9f)}, {256.0f, glm::vec3(1.0f)}
}};
constexpr std::array<float, 5> materialX{-4.0f, -2.0f, 0.0f, 2.0f, 4.0f};
constexpr std::array<float, 5> distanceZ{-2.0f, -6.0f, -10.0f, -16.0f, -24.0f};
constexpr float distanceRowX = 0.0f;
constexpr float railY = 2.25f;
constexpr float railZ = -1.25f;
constexpr float railTravel = 5.5f;
constexpr float lightPeriod = 20.0f;
constexpr int demoFps = 24;
constexpr int demoSeconds = 36;
constexpr int spotlightSecond = 22;
const glm::vec3 standCenter(0.0f, 0.0f, -2.0f);
const glm::vec3 worldUp(0.0f, 1.0f, 0.0f);
const glm::vec3 overviewEye(10.4f, 14.5f, 14.4f);
const glm::vec3 overviewTarget(0.35f, 0.0f, -6.25f);
constexpr float overviewFov = 32.0f;

struct Settings {
    bool blinn = true;
    bool specularMap = true;
    bool attenuation = true;
    bool spotlight = false;
    bool paused = false;
    float shininessScale = 1.0f;
};

struct Camera {
    glm::vec3 eye = overviewEye;
    glm::vec3 front = glm::normalize(overviewTarget - overviewEye);
    float yaw = glm::degrees(std::atan2(front.z, front.x));
    float pitch = glm::degrees(std::asin(front.y));
    float fov = overviewFov;
    double lastX = 0;
    double lastY = 0;
    bool firstMouse = true;
};

struct AppState {
    Settings settings;
    Camera camera;
};

AppState& appState(GLFWwindow* window) {
    return *static_cast<AppState*>(glfwGetWindowUserPointer(window));
}

void updateWindowTitle(GLFWwindow* window, const Settings& settings) {
    char title[224];
    std::snprintf(title, sizeof(title),
        "Week 14 | B: %s | M: map %s | N: attenuation %s | P: %s | [ ]: x%.2f%s",
        settings.blinn ? "Blinn-Phong" : "Phong", settings.specularMap ? "ON" : "OFF",
        settings.attenuation ? "ON" : "OFF", settings.spotlight ? "Spotlight" : "Point light",
        settings.shininessScale, settings.paused ? " | F: paused" : "");
    glfwSetWindowTitle(window, title);
}

void keyCallback(GLFWwindow* window, int key, int, int action, int) {
    if (action != GLFW_PRESS) return;
    AppState& state = appState(window);
    Settings& settings = state.settings;
    switch (key) {
        case GLFW_KEY_B: settings.blinn = !settings.blinn; break;
        case GLFW_KEY_M: settings.specularMap = !settings.specularMap; break;
        case GLFW_KEY_N: settings.attenuation = !settings.attenuation; break;
        case GLFW_KEY_P: settings.spotlight = !settings.spotlight; break;
        case GLFW_KEY_LEFT_BRACKET:
            settings.shininessScale = std::max(0.5f, settings.shininessScale * 0.5f);
            break;
        case GLFW_KEY_RIGHT_BRACKET:
            settings.shininessScale = std::min(4.0f, settings.shininessScale * 2.0f);
            break;
        case GLFW_KEY_F: settings.paused = !settings.paused; break;
        case GLFW_KEY_R: state.camera = Camera{}; break;
        case GLFW_KEY_ESCAPE: glfwSetWindowShouldClose(window, GLFW_TRUE); break;
        default: return;
    }
    updateWindowTitle(window, settings);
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

glm::vec3 lightPosition(float time) {
    constexpr float fullTurn = 6.28318530718f;
    return {railTravel * std::sin(fullTurn * time / lightPeriod), railY, railZ};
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
    const int channels = specularMap ? STBI_grey : STBI_rgb;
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
    glTexImage2D(GL_TEXTURE_2D, 0, specularMap ? GL_R8 : GL_SRGB8, width, height, 0,
                 specularMap ? GL_RED : GL_RGB, GL_UNSIGNED_BYTE, data);
    glGenerateMipmap(GL_TEXTURE_2D);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    stbi_image_free(data);
    return id;
}

glm::mat4 boxModel(const glm::vec3& position, const glm::vec3& scale) {
    return glm::scale(glm::translate(glm::mat4(1.0f), position), scale);
}

struct Scene {
    GLuint surface, flat, vao, vbo, diffuseMap, specularMap;

    explicit Scene(const std::filesystem::path& assets) {
        surface = createProgram(vertexSrc, fragmentSrc);
        flat = createProgram(flatVertexSrc, flatFragmentSrc);
        if (!surface || !flat) throw std::runtime_error("Cannot create shaders");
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
        glUniform1i(glGetUniformLocation(surface, "material.diffuseMap"), 0);
        glUniform1i(glGetUniformLocation(surface, "material.specularMap"), 1);
        glUniform3f(glGetUniformLocation(surface, "light.ambient"), 0.21f, 0.21f, 0.21f);
        glUniform3f(glGetUniformLocation(surface, "light.diffuse"), 0.9f, 0.9f, 0.9f);
        glUniform3f(glGetUniformLocation(surface, "light.specular"), 1.0f, 1.0f, 1.0f);
        glUniform1f(glGetUniformLocation(surface, "light.constant"), 1.0f);
        glUniform1f(glGetUniformLocation(surface, "light.linear"), 0.09f);
        glUniform1f(glGetUniformLocation(surface, "light.quadratic"), 0.032f);
        glUniform1f(glGetUniformLocation(surface, "light.cutOff"), std::cos(glm::radians(12.5f)));
        glUniform1f(glGetUniformLocation(surface, "light.outerCutOff"), std::cos(glm::radians(17.5f)));
    }

    ~Scene() {
        glDeleteVertexArrays(1, &vao);
        glDeleteBuffers(1, &vbo);
        glDeleteTextures(1, &diffuseMap);
        glDeleteTextures(1, &specularMap);
        glDeleteProgram(surface);
        glDeleteProgram(flat);
    }

    void render(int width, int height, const Camera& camera, const Settings& settings, float time) const {
        glViewport(0, 0, width, height);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        const glm::mat4 view = glm::lookAt(camera.eye, camera.eye + camera.front, worldUp);
        const glm::mat4 projection = glm::perspective(glm::radians(camera.fov),
            static_cast<float>(width) / static_cast<float>(height), 0.1f, 100.0f);
        const glm::vec3 lamp = lightPosition(time);
        const glm::vec3 direction = glm::normalize(standCenter - lamp);

        glBindVertexArray(vao);
        glUseProgram(surface);
        glUniformMatrix4fv(glGetUniformLocation(surface, "view"), 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(glGetUniformLocation(surface, "projection"), 1, GL_FALSE, glm::value_ptr(projection));
        glUniform3fv(glGetUniformLocation(surface, "viewPos"), 1, glm::value_ptr(camera.eye));
        glUniform3fv(glGetUniformLocation(surface, "light.position"), 1, glm::value_ptr(lamp));
        glUniform3fv(glGetUniformLocation(surface, "light.direction"), 1, glm::value_ptr(direction));
        glUniform1i(glGetUniformLocation(surface, "useBlinn"), settings.blinn);
        glUniform1i(glGetUniformLocation(surface, "useSpecularMap"), settings.specularMap);
        glUniform1i(glGetUniformLocation(surface, "useAttenuation"), settings.attenuation);
        glUniform1i(glGetUniformLocation(surface, "useSpotlight"), settings.spotlight);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, diffuseMap);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, specularMap);

        const GLint modelLocation = glGetUniformLocation(surface, "model");
        const GLint normalLocation = glGetUniformLocation(surface, "normalMatrix");
        const GLint specularLocation = glGetUniformLocation(surface, "material.specular");
        const GLint shininessLocation = glGetUniformLocation(surface, "material.shininess");
        const auto drawCube = [&](const glm::vec3& position, const MaterialPreset& material) {
            const glm::mat4 model = glm::translate(glm::mat4(1.0f), position);
            const glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(model)));
            glUniformMatrix4fv(modelLocation, 1, GL_FALSE, glm::value_ptr(model));
            glUniformMatrix3fv(normalLocation, 1, GL_FALSE, glm::value_ptr(normalMatrix));
            glUniform3fv(specularLocation, 1, glm::value_ptr(material.specular));
            glUniform1f(shininessLocation, material.shininess * settings.shininessScale);
            glDrawArrays(GL_TRIANGLES, 0, 36);
        };
        for (std::size_t i = 0; i < materials.size(); ++i) drawCube({materialX[i], 0.0f, 0.0f}, materials[i]);
        for (float z : distanceZ) drawCube({distanceRowX, 0.0f, z}, materials[2]);

        glUseProgram(flat);
        const glm::mat4 viewProjection = projection * view;
        const GLint mvpLocation = glGetUniformLocation(flat, "mvp");
        const GLint colorLocation = glGetUniformLocation(flat, "color");
        const auto drawFlat = [&](const glm::vec3& position, const glm::vec3& scale, const glm::vec3& color) {
            const glm::mat4 mvp = viewProjection * boxModel(position, scale);
            glUniformMatrix4fv(mvpLocation, 1, GL_FALSE, glm::value_ptr(mvp));
            glUniform3fv(colorLocation, 1, glm::value_ptr(color));
            glDrawArrays(GL_TRIANGLES, 0, 36);
        };
        // Low plinths mark the two rows, including cubes near the dark end of the attenuation test.
        drawFlat({0.0f, -0.575f, 0.0f}, {9.55f, 0.15f, 1.6f}, {0.11f, 0.15f, 0.20f});
        drawFlat({0.0f, -0.63f, 0.805f}, {9.45f, 0.025f, 0.02f}, {0.78f, 0.47f, 0.21f});
        drawFlat({0.0f, -0.674f, -12.95f}, {0.07f, 0.02f, 23.1f}, {0.16f, 0.32f, 0.39f});
        for (float z : distanceZ) {
            drawFlat({distanceRowX, -0.585f, z}, {1.44f, 0.17f, 1.42f}, {0.16f, 0.24f, 0.32f});
            drawFlat({distanceRowX + 0.723f, -0.575f, z}, {0.016f, 0.04f, 1.27f}, {0.30f, 0.64f, 0.69f});
        }
        drawFlat(lamp, glm::vec3(0.25f), glm::vec3(1.0f));
    }
};

Camera aimedCamera(const glm::vec3& eye, const glm::vec3& target, float fov) {
    Camera camera;
    camera.eye = eye;
    camera.front = glm::normalize(target - eye);
    camera.fov = fov;
    return camera;
}

Camera highlightCamera(const glm::vec3& highlight, float time, float distance,
                       const glm::vec3& target, float fov) {
    const glm::vec3 L = glm::normalize(lightPosition(time) - highlight);
    return aimedCamera(highlight + distance * glm::reflect(-L, worldUp), target, fov);
}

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
    const char* filenames[] = {"01-stand", "02-phong", "03-blinn", "04-no-specmap",
                                "05-no-attenuation", "06-spotlight", "07-closeup-E"};
    std::filesystem::create_directories(directory);
    std::vector<unsigned char> pixels;
    AppState& state = appState(window);
    for (int i = 0; i < 7; ++i) {
        state.settings = Settings{};
        Camera camera;
        float time = 0.0f;
        if (i >= 1 && i <= 3) {
            time = 2.3f;
            const glm::vec3 highlight(2.453f, 0.5f, 0.10f);
            camera = highlightCamera(highlight, time, 3.6f, {1.70f, 0.08f, -0.12f}, 44.0f);
        }
        if (i == 1) keyCallback(window, GLFW_KEY_B, 0, GLFW_PRESS, 0);
        if (i == 3) keyCallback(window, GLFW_KEY_M, 0, GLFW_PRESS, 0);
        if (i == 4) keyCallback(window, GLFW_KEY_N, 0, GLFW_PRESS, 0);
        if (i == 5) keyCallback(window, GLFW_KEY_P, 0, GLFW_PRESS, 0);
        if (i == 6) {
            time = 3.85f;
            const glm::vec3 highlight(4.455f, 0.5f, 0.05f);
            camera = highlightCamera(highlight, time, 2.55f, {4.0f, 0.03f, 0.0f}, 35.0f);
        }
        scene.render(width, height, camera, state.settings, time);
        readFrame(width, height, pixels);
        savePpm(directory / (std::string(filenames[i]) + ".ppm"), width, height, pixels);
    }
}

void writeDemo(GLFWwindow* window, const Scene& scene, int width, int height) {
#ifdef _WIN32
    if (_setmode(_fileno(stdout), _O_BINARY) == -1) throw std::runtime_error("Cannot set binary stdout");
#endif
    AppState& state = appState(window);
    std::vector<unsigned char> pixels;
    std::vector<unsigned char> topDown(static_cast<std::size_t>(width) * height * 3);
    const std::size_t rowSize = static_cast<std::size_t>(width) * 3;
    for (int frame = 0; frame < demoFps * demoSeconds; ++frame) {
        if (frame == demoFps * spotlightSecond) keyCallback(window, GLFW_KEY_P, 0, GLFW_PRESS, 0);
        const float time = static_cast<float>(frame) / demoFps;
        scene.render(width, height, state.camera, state.settings, time);
        readFrame(width, height, pixels);
        for (int y = 0; y < height; ++y)
            std::copy_n(pixels.data() + (height - 1 - y) * rowSize, rowSize, topDown.data() + y * rowSize);
        if (std::fwrite(topDown.data(), 1, topDown.size(), stdout) != topDown.size())
            throw std::runtime_error("Cannot write demo frame");
    }
}

int run(GLFWwindow* window, const std::filesystem::path& assets, const std::filesystem::path& captures,
        bool demo) {
    Scene scene(assets);
    AppState state;
    glfwSetWindowUserPointer(window, &state);
    updateWindowTitle(window, state.settings);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glClearColor(0.048f, 0.068f, 0.107f, 1.0f);

    int width, height;
    glfwGetFramebufferSize(window, &width, &height);
    if (width <= 0 || height <= 0) throw std::runtime_error("Invalid framebuffer size");
    if (!captures.empty()) {
        captureScreenshots(window, scene, captures, width, height);
        return 0;
    }
    if (demo) {
        if (width != 1280 || height != 720) throw std::runtime_error("Demo requires a 1280x720 framebuffer");
        writeDemo(window, scene, width, height);
        return 0;
    }

    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    glfwSetCursorPosCallback(window, mouseCallback);
    glfwSetScrollCallback(window, scrollCallback);
    glfwSetKeyCallback(window, keyCallback);
    glfwSetWindowFocusCallback(window, [](GLFWwindow* w, int) { appState(w).camera.firstMouse = true; });
    glfwSwapInterval(1);
    double lastTime = glfwGetTime();
    float lightTime = 0.0f;
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        const double now = glfwGetTime();
        const float dt = static_cast<float>(now - lastTime);
        lastTime = now;
        processInput(window, state.camera, std::min(dt, 0.05f));
        if (!state.settings.paused) lightTime = std::fmod(lightTime + dt, lightPeriod);
        glfwGetFramebufferSize(window, &width, &height);
        if (width == 0 || height == 0) {
            glfwWaitEventsTimeout(0.1);
            continue;
        }
        scene.render(width, height, state.camera, state.settings, lightTime);
        glfwSwapBuffers(window);
    }
    glfwSetWindowUserPointer(window, nullptr);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    const bool demo = argc == 2 && std::string(argv[1]) == "--demo";
    const bool capture = argc == 3 && std::string(argv[1]) == "--capture";
    if (argc != 1 && !demo && !capture) {
        std::cerr << "Usage: week14-srs [--capture DIRECTORY | --demo]\n";
        return 1;
    }

    glfwSetErrorCallback([](int, const char* message) { std::cerr << "GLFW: " << message << '\n'; });
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    if (demo || capture) glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* window = glfwCreateWindow(1280, 720, "Week 14 | Material stand", nullptr, nullptr);
    if (!window) {
        glfwTerminate();
        return 1;
    }

    int result = 1;
    glfwMakeContextCurrent(window);
    if (gladLoadGL(glfwGetProcAddress)) {
        try {
            const std::filesystem::path captures = capture ? std::filesystem::path(argv[2]) : std::filesystem::path{};
            result = run(window, assetDirectory(argv[0]), captures, demo);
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
