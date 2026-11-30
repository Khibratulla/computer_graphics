#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_WINDOWS_UTF8
#include <stb_image.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <fstream>
#include <vector>
#include <string>
#include <stdexcept>
#include <iostream>

#ifndef ASSET_DIR
#define ASSET_DIR "assets"
#endif

const char* vertexSrc = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec2 aTexCoord;
layout (location = 2) in vec3 aNormal;
uniform mat4 uModel, uView, uProjection;
uniform mat3 normalMatrix;
uniform vec3 lightPos, lightColor;
uniform float ambientStrength;
uniform bool useMax;
out vec2 vTexCoord;
out vec3 FragPos, Normal, LightResult;
void main() {
    FragPos = vec3(uModel * vec4(aPos, 1.0));
    Normal = normalMatrix * aNormal;
    float d = dot(normalize(Normal), normalize(lightPos - FragPos));
    LightResult = (ambientStrength + (useMax ? max(d, 0.0) : d)) * lightColor;
    vTexCoord = aTexCoord;
    gl_Position = uProjection * uView * vec4(FragPos, 1.0);
}
)";
const char* fragmentSrc = R"(
#version 330 core
in vec2 vTexCoord;
in vec3 FragPos, Normal, LightResult;
uniform sampler2D ourTexture;
uniform vec3 lightPos, lightColor;
uniform float ambientStrength;
uniform bool useMax, gouraud, emissive;
out vec4 FragColor;
void main() {
    if (emissive) { FragColor = vec4(1.0); return; }
    vec3 norm = normalize(Normal);
    vec3 lightDir = normalize(lightPos - FragPos);
    float d = dot(norm, lightDir);
    vec3 ambient = ambientStrength * lightColor;
    vec3 diffuse = (useMax ? max(d, 0.0) : d) * lightColor;
    vec3 result = gouraud ? LightResult : ambient + diffuse;
    FragColor = vec4(result, 1.0) * texture(ourTexture, vTexCoord);
}
)";

const glm::vec3 initialCamPos(0.0f, 0.0f, 3.0f);
const glm::vec3 initialCamFront(0.0f, 0.0f, -1.0f);
const glm::vec3 camUp(0.0f, 1.0f, 0.0f);
constexpr float initialYaw = -90.0f;
constexpr float initialPitch = 0.0f;
constexpr float initialFov = 45.0f;

glm::vec3 camPos = initialCamPos;
glm::vec3 camFront = initialCamFront;
float yaw = initialYaw;
float pitch = initialPitch;
float fov = initialFov;
double lastX = 0.0;
double lastY = 0.0;
bool firstMouse = true;
bool invertY = false;
float ambientStrength = 0.1f;
int experiment = 1;
bool paused = false, wrongNormal = false, useMax = true, gouraud = false;
float lightTime = 0.0f;
const char* modeNames[] = {"", "Orbit light", "Without max", "Normal matrix", "Ambient", "Gouraud vs Phong"};
void updateWindowTitle(GLFWwindow* window) {
    char title[256];
    std::snprintf(title, sizeof(title),
        "Week 13 | %s | ambient=%.2f | %s | normal=%s | %s | 1-5 modes, N/G/F, O/L",
        modeNames[experiment], ambientStrength, useMax ? "max ON" : "max OFF",
        wrongNormal ? "WRONG" : "inverse transpose", gouraud ? "Gouraud" : "Phong");
    glfwSetWindowTitle(window, title);
}
void setExperiment(int mode) {
    experiment = mode; ambientStrength = mode == 2 ? 0.4f : 0.1f;
    useMax = mode != 2; wrongNormal = false; gouraud = false;
    paused = false; lightTime = 0.0f;
}

void mouseCallback(GLFWwindow* window, double x, double y) {
    if (firstMouse) {
        lastX = x;
        lastY = y;
        firstMouse = false;
        return;
    }

    const float xoffset = static_cast<float>(x - lastX);
    float yoffset = static_cast<float>(lastY - y);
    lastX = x;
    lastY = y;
    if (invertY) yoffset = -yoffset;

    constexpr float sensitivity = 0.1f;
    yaw = std::fmod(yaw + xoffset * sensitivity, 360.0f);
    pitch = std::clamp(pitch + yoffset * sensitivity, -89.0f, 89.0f);

    const float yawRadians = glm::radians(yaw);
    const float pitchRadians = glm::radians(pitch);
    const float horizontal = std::cos(pitchRadians);
    camFront = glm::normalize(glm::vec3(std::cos(yawRadians) * horizontal,
                                       std::sin(pitchRadians),
                                       std::sin(yawRadians) * horizontal));
    updateWindowTitle(window);
}

void scrollCallback(GLFWwindow* window, double, double yoffset) {
    fov = std::clamp(fov - static_cast<float>(yoffset), 1.0f, 90.0f);
    updateWindowTitle(window);
}

void keyCallback(GLFWwindow* window, int key, int, int action, int) {
    // A held key produces GLFW_REPEAT events. These actions run once per press.
    if (action != GLFW_PRESS) return;
    if (key >= GLFW_KEY_1 && key <= GLFW_KEY_5) {
        setExperiment(key - GLFW_KEY_1 + 1);
        updateWindowTitle(window);
    }
    if (key == GLFW_KEY_N) wrongNormal = !wrongNormal;
    if (key == GLFW_KEY_G) gouraud = !gouraud;
    if (key == GLFW_KEY_F) paused = !paused;
    if (key == GLFW_KEY_M) useMax = !useMax;
    if (key == GLFW_KEY_N || key == GLFW_KEY_G || key == GLFW_KEY_F || key == GLFW_KEY_M)
        updateWindowTitle(window);
    if (key == GLFW_KEY_I) {
        invertY = !invertY;
        updateWindowTitle(window);
    }
    if (key == GLFW_KEY_P) {
        std::cout << std::fixed << std::setprecision(2)
                  << "camPos   = (" << camPos.x << ", " << camPos.y << ", " << camPos.z << ")\n"
                  << "camFront = (" << camFront.x << ", " << camFront.y << ", " << camFront.z << ")\n"
                  << std::setprecision(1)
                  << "yaw = " << yaw << "   pitch = " << pitch << "   fov = " << fov << '\n'
                  << std::setprecision(6)
                  << "length = " << glm::length(camFront) << std::endl;
    }
    if (key == GLFW_KEY_R) {
        camPos = initialCamPos;
        camFront = initialCamFront;
        yaw = initialYaw;
        pitch = initialPitch;
        fov = initialFov;
        updateWindowTitle(window);
    }
}

void processInput(GLFWwindow* window, float dt) {
    if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
        glfwSetWindowShouldClose(window, true);

    const float previousAmbient = ambientStrength;
    if (glfwGetKey(window, GLFW_KEY_O) == GLFW_PRESS) ambientStrength += 0.3f * dt;
    if (glfwGetKey(window, GLFW_KEY_L) == GLFW_PRESS) ambientStrength -= 0.3f * dt;
    ambientStrength = std::clamp(ambientStrength, 0.0f, 0.5f);
    if (ambientStrength != previousAmbient) updateWindowTitle(window);

    float speed = 2.5f * dt;
    if (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
        glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS ||
        glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS)
        speed *= 2.0f;

    const glm::vec3 right = glm::normalize(glm::cross(camFront, camUp));
    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) camPos += speed * camFront;
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) camPos -= speed * camFront;
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) camPos -= speed * right;
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) camPos += speed * right;
    if (glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS) camPos += speed * camUp;
    if (glfwGetKey(window, GLFW_KEY_C) == GLFW_PRESS) camPos -= speed * camUp;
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

unsigned int loadTexture(const char* path) {
    stbi_set_flip_vertically_on_load(true);
    int width, height, channels;
    unsigned char* data = stbi_load(path, &width, &height, &channels, 0);
    if (!data) {
        std::cerr << "Texture load failed: " << path << "\n"
                  << stbi_failure_reason() << std::endl;
        return 0;
    }
    const GLenum formats[] = {0, GL_RED, GL_RG, GL_RGB, GL_RGBA};
    const GLenum format = formats[channels];
    unsigned int id;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    // RGB rows need not be a multiple of four bytes when the image is replaced.
    int previousAlignment;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &previousAlignment);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0,
                 format, GL_UNSIGNED_BYTE, data);
    glGenerateMipmap(GL_TEXTURE_2D);
    glPixelStorei(GL_UNPACK_ALIGNMENT, previousAlignment);
    stbi_image_free(data);
    std::cout << path << "  " << width << "x" << height
              << "  channels: " << channels << std::endl;
    return id;
}

// Deterministic captures use the same shaders and render loop as the interactive app.
void captureFrame(const std::string& path, int width, int height) {
    std::vector<unsigned char> pixels(width * height * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << width << " " << height << "\n255\n";
    for (int y = height - 1; y >= 0; --y)
        out.write(reinterpret_cast<const char*>(pixels.data() + y * width * 3), width * 3);
    if (!out) throw std::runtime_error("Cannot write capture: " + path);
}
int main(int argc, char** argv) {
    const bool capture = argc == 3 && std::string(argv[1]) == "--capture";
    if (!glfwInit()) {
        std::cerr << "GLFW initialization failed.\n";
        return 1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    if (capture) glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* window = glfwCreateWindow(900, 700, "Week 13: Diffuse lighting", nullptr, nullptr);
    if (!window) {
        std::cerr << "OpenGL window creation failed.\n";
        glfwTerminate();
        return 1;
    }

    glfwMakeContextCurrent(window);
    if (!gladLoadGL(glfwGetProcAddress)) {
        std::cerr << "OpenGL loading failed.\n";
        glfwTerminate();
        return 1;
    }
    glfwSwapInterval(1);
    if (!capture) glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    glfwSetCursorPosCallback(window, mouseCallback);
    glfwSetScrollCallback(window, scrollCallback);
    glfwSetKeyCallback(window, keyCallback);
    glfwSetWindowFocusCallback(window, [](GLFWwindow*, int) { firstMouse = true; });
    updateWindowTitle(window);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);

    const unsigned int shader = createProgram(vertexSrc, fragmentSrc);
    if (!shader) {
        glfwTerminate();
        return 1;
    }
    const int locModel = glGetUniformLocation(shader, "uModel");
    const int locView = glGetUniformLocation(shader, "uView");
    const int locProjection = glGetUniformLocation(shader, "uProjection");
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

    const glm::vec3 cubePositions[] = {
        { 0.0f,  0.0f,  0.0f},
        { 2.0f,  0.5f, -2.0f},
        {-1.8f, -0.3f, -1.0f},
        { 1.2f, -0.8f, -3.5f},
        {-2.2f,  1.0f, -4.0f}
    };

    unsigned int vao, vbo;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), nullptr);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float),
                          reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float),
                          reinterpret_cast<void*>(5 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glUseProgram(shader);
    glUniform1i(glGetUniformLocation(shader, "ourTexture"), 0);
    const unsigned int tex1 = loadTexture(ASSET_DIR "/container.png");
    if (!tex1) { glfwTerminate(); return 1; }
    glClearColor(0.08f, 0.09f, 0.13f, 1.0f);
    std::cout << "1 Orbit | 2 No max | 3 Normal matrix | 4 Ambient | 5 Shading\n"
              << "O/L ambient | N wrong/correct normal | G Gouraud/Phong | F freeze light | M max\n"
              << "WASD, Space/C, Mouse, Wheel: camera | R reset | Esc exit\n";
    const char* captures[] = {"01-basic", "02-light-moving", "03-no-max", "04-wrong-normal",
        "05-right-normal", "06-ambient-0", "07-ambient-05", "08-gouraud", "09-phong",
        "10-ambient-01", "11-with-max"};
    int frame = 0;
    double lastTime = glfwGetTime();
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        const double now = glfwGetTime();
        const float dt = static_cast<float>(now - lastTime);
        lastTime = now;
        processInput(window, dt);
        if (!paused) lightTime += dt;
        if (capture) {
            const int modes[] = {1,1,2,3,3,4,4,5,5,4,2};
            setExperiment(modes[frame]);
            lightTime = frame == 1 ? 1.8f : 0.0f;
            wrongNormal = frame == 3; gouraud = frame == 7;
            if (frame == 5) ambientStrength = 0.0f;
            if (frame == 6) ambientStrength = 0.5f;
            if (frame == 10) useMax = true;
        }

        int width, height;
        glfwGetFramebufferSize(window, &width, &height);
        if (width == 0 || height == 0) continue;

        glViewport(0, 0, width, height);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        const glm::mat4 projection =
            glm::perspective(glm::radians(fov), static_cast<float>(width) / height, 0.1f, 100.0f);
        glm::vec3 eye = camPos;
        glm::vec3 target = camPos + camFront;
        if (capture) {
            eye = experiment == 3 ? glm::vec3(3.8f,2.5f,6.5f) : glm::vec3(2.5f,1.8f,4.0f);
            if (experiment == 2) eye = glm::vec3(2.5f,1.8f,-4.0f);
            if (experiment == 5) eye = glm::vec3(0.0f,0.0f,3.0f);
            target = glm::vec3(0.0f);
        }
        const glm::mat4 view = glm::lookAt(eye, target, camUp);
        glm::vec3 lightPos(1.2f, 1.0f, 2.0f);
        if (experiment == 1) lightPos = glm::vec3(1.5f * std::sin(lightTime), 1.0f, 1.5f * std::cos(lightTime));
        if (experiment == 2) lightPos = glm::vec3(0,0,2);
        if (experiment == 3) lightPos = glm::vec3(3,0,2);
        if (experiment == 5) lightPos = glm::vec3(0,0,1.2f);
        glUniform3fv(glGetUniformLocation(shader, "lightPos"), 1, glm::value_ptr(lightPos));
        glUniform3f(glGetUniformLocation(shader, "lightColor"), 1,1,1);
        glUniform1f(glGetUniformLocation(shader, "ambientStrength"), ambientStrength);
        glUniform1i(glGetUniformLocation(shader, "useMax"), useMax);
        glUniform1i(glGetUniformLocation(shader, "gouraud"), gouraud);
        glUniform1i(glGetUniformLocation(shader, "emissive"), false);

        glUniformMatrix4fv(locView, 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(locProjection, 1, GL_FALSE, glm::value_ptr(projection));
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex1);
        glBindVertexArray(vao);
        const int count = experiment == 1 ? 5 : 1;
        for (int i = 0; i < count; ++i) {
            glm::mat4 model = glm::translate(glm::mat4(1.0f), cubePositions[i]);
            if (experiment == 3 && i == 0) {
                model = glm::scale(model, glm::vec3(1.0f, 2.5f, 1.0f));
                model = glm::rotate(model, glm::radians(45.0f), glm::vec3(0,0,1));
            }
            // Computed separately for every cube, after its complete model transform.
            const glm::mat3 normalMatrix = wrongNormal ? glm::mat3(model)
                : glm::transpose(glm::inverse(glm::mat3(model)));
            glUniformMatrix3fv(glGetUniformLocation(shader, "normalMatrix"), 1, GL_FALSE, glm::value_ptr(normalMatrix));
            glUniformMatrix4fv(locModel, 1, GL_FALSE, glm::value_ptr(model));
            glDrawArrays(GL_TRIANGLES, 0, 36);
        }
        // Optional task Q1: white unlit cube at the point-light position, same VAO.
        const glm::mat4 lamp = glm::scale(glm::translate(glm::mat4(1), lightPos), glm::vec3(0.1f));
        glUniform1i(glGetUniformLocation(shader, "emissive"), true);
        glUniformMatrix4fv(locModel, 1, GL_FALSE, glm::value_ptr(lamp));
        if (experiment != 5) glDrawArrays(GL_TRIANGLES, 0, 36);
        if (glGetError() != GL_NO_ERROR) { std::cerr << "OpenGL error\n"; return 2; }
        if (capture) {
            glFinish();
            captureFrame(std::string(argv[2]) + "/" + captures[frame] + ".ppm", width, height);
            if (++frame == 11) glfwSetWindowShouldClose(window, true);
        }
        glfwSwapBuffers(window);
    }

    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteTextures(1, &tex1);
    glDeleteProgram(shader);
    glfwTerminate();
    return 0;
}
