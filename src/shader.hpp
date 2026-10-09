#pragma once

#include <array>
#include <stdint.h>
#include <vector>
#include <string>

// A shader is composed of multiple sources, compiled and linked into a single program.
// Each source can be a particular type: vertex, geometry, or fragment.
// By composing multiple types and linking them together, you can construct a shader pipeline.
// When you are finished, bind a shader, vertex array (mesh), and some textures, then call glDrawArrays()
// In a nutshell, this is how you draw graphics in modern OpenGL 4.6

class Shader {
public:
    Shader() = default;
    Shader(Shader&&) = default;
    Shader(const Shader&) = default;
    ~Shader() = default;
    
    void init(const char* name); // initialize shader program
    void destroy(); // delete shader program

    bool bind();                        // bind the shader program
    static void unbind();               // unbind the shader program
    int uniform(const char* name);      // return a handle to a shader variable within the compiled program
    template <std::size_t N>
    int uniform(const char (&name)[N])
    {
        return uniformWithHash(name, uniformLiteralHash(name));
    }
    bool isInitialized() const { return program != 0; }

    enum class Type {
        Vertex,
        Geometry,
        Fragment,
    };

    void bindAttribLocation(const char* attribute, int location);
    bool compile(const char* source, size_t len, Type type);
    bool link();
    
    bool operator==(const Shader& rhs) const {
        return program == rhs.program;
    }

private:
    struct UniformLocation {
        std::string name;
        uint32_t hash;
        int handle;
    };

    const char* name = "untitled";
    std::vector<uint32_t> shaders;
    std::vector<UniformLocation> uniforms;
    std::array<int16_t, 32> uniformHashSlots = [] {
        std::array<int16_t, 32> result{};
        result.fill(-1);
        return result;
    }();
    bool uniformHashTableFull = false;
    uint32_t program = 0;

    int uniformWithHash(const char* name, uint32_t hash);

    template <std::size_t N>
    static constexpr uint32_t uniformLiteralHash(const char (&name)[N])
    {
        uint32_t hash = 2166136261u;
        for ( std::size_t index = 0; index + 1 < N; ++index )
        {
            hash ^= static_cast<unsigned char>(name[index]);
            hash *= 16777619u;
        }
        return hash;
    }
};
