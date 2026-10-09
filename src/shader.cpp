#include "shader.hpp"
#include "main.hpp"

#include <cstring>

void Shader::init(const char* name) {
    if (isInitialized()) {
        return;
    }
    this->name = name;
    program = GL_CHECK_ERR_RET(glCreateProgram());
    if (program) {
        printlog("initialized shader program '%s' successfully", name);
    } else {
        printlog("failed to initialize shader program '%s'", name);
    }
}

void Shader::destroy() {
    if (program) {
        for (auto shader: shaders) {
            if (shader) {
                GL_CHECK_ERR(glDetachShader(program, shader));
                GL_CHECK_ERR(glDeleteShader(shader));
            }
        }
        GL_CHECK_ERR(glDeleteProgram(program));
        uniforms.clear();
        uniformHashSlots.fill(-1);
        uniformHashTableFull = false;
        shaders.clear();
        program = 0;
    }
}

static unsigned int currentActiveShader = 0;

static uint32_t shaderUniformHash(const char* name)
{
	uint32_t hash = 2166136261u;
	for ( const unsigned char* character = reinterpret_cast<const unsigned char*>(name);
		character && *character;
		++character )
	{
		hash ^= *character;
		hash *= 16777619u;
	}
	return hash;
}

bool Shader::bind() {
    if (currentActiveShader != program) {
        GL_CHECK_ERR(glUseProgram(program));
        currentActiveShader = program;
    }
    return program != 0;
}

void Shader::unbind() {
    if (currentActiveShader) {
        GL_CHECK_ERR(glUseProgram(0));
        currentActiveShader = 0;
    }
}

int Shader::uniform(const char* name) {
	return uniformWithHash(name, shaderUniformHash(name));
}

int Shader::uniformWithHash(const char* name, const uint32_t hash) {
    // Uniform handles are requested repeatedly while drawing. Use a compact
    // fixed hash index so common per-draw lookups do not scan every prior
    // uniform. The string comparison remains the authority for collisions.
    if ( !uniformHashTableFull )
    {
        constexpr std::size_t slotMask = 32 - 1;
        std::size_t slot = hash & slotMask;
        for ( std::size_t probe = 0; probe < uniformHashSlots.size(); ++probe )
        {
            const int16_t uniformIndex = uniformHashSlots[slot];
            if ( uniformIndex < 0 )
            {
                break;
            }
            const UniformLocation& uniform = uniforms[static_cast<std::size_t>(uniformIndex)];
            if ( uniform.hash == hash && std::strcmp(uniform.name.c_str(), name) == 0 )
            {
                return uniform.handle;
            }
            slot = (slot + 1) & slotMask;
        }
    }
    else
    {
        // Preserve correctness if a future shader grows beyond the fixed
        // index capacity. This path is initialization-time/exceptional.
        for ( const auto& uniform : uniforms )
        {
            if ( uniform.hash == hash && std::strcmp(uniform.name.c_str(), name) == 0 )
            {
                return uniform.handle;
            }
        }
    }

    int handle = GL_CHECK_ERR_RET(glGetUniformLocation(program, (GLchar*)name));
    if (handle == -1) {
        printlog("uniform %s not found!", name);
    }
    const int uniformIndex = static_cast<int>(uniforms.size());
    uniforms.push_back({ std::string(name), hash, handle });
    if ( !uniformHashTableFull )
    {
        constexpr std::size_t slotMask = 32 - 1;
        std::size_t slot = hash & slotMask;
        bool indexed = false;
        for ( std::size_t probe = 0; probe < uniformHashSlots.size(); ++probe )
        {
            if ( uniformHashSlots[slot] < 0 )
            {
                if ( uniformIndex <= INT16_MAX )
                {
                    uniformHashSlots[slot] = static_cast<int16_t>(uniformIndex);
                    indexed = true;
                }
                break;
            }
            slot = (slot + 1) & slotMask;
        }
        if ( !indexed )
        {
            uniformHashTableFull = true;
        }
    }
    return handle;
}

void Shader::bindAttribLocation(const char* attribute, int location) {
    GL_CHECK_ERR(glBindAttribLocation(program, location, attribute));
}

bool Shader::compile(const char* source, size_t len, Shader::Type type) {
    GLenum glType;
    switch (type) {
    default: return false;
    case Shader::Type::Vertex: glType = GL_VERTEX_SHADER; break;
    case Shader::Type::Geometry: glType = GL_GEOMETRY_SHADER; break;
    case Shader::Type::Fragment: glType = GL_FRAGMENT_SHADER; break;
    }

    // For all versions of OpenGL 3.3 and above, the corresponding
    // GLSL version matches the OpenGL version. So GL 4.1 uses GLSL 4.10.
    // see https://www.khronos.org/opengl/wiki/Core_Language_(GLSL)
    // for more details
    
    const char version[] = "#version 150 core\n";
    const char* sources[2] = {version, source};
    const int lens[2] = {(int)sizeof(version) - 1, (int)len};
    
    auto shader = GL_CHECK_ERR_RET(glCreateShader(glType));
    GL_CHECK_ERR(glShaderSource(shader, 2, sources, lens));
    GL_CHECK_ERR(glCompileShader(shader));

    GLint status;
    GL_CHECK_ERR(glGetShaderiv(shader, GL_COMPILE_STATUS, &status));
    if (status) {
        GL_CHECK_ERR(glAttachShader(program, shader));
        shaders.push_back(shader);
        printlog("compiled shader %d successfully", (int)shaders.size());
        return true;
    } else {
        char log[1024];
        GL_CHECK_ERR(glGetShaderInfoLog(shader, (GLint)sizeof(log), nullptr, (GLchar*)log));
        printlog("failed to compile shader: %s", log);
        GL_CHECK_ERR(glDeleteShader(shader));
        return false;
    }
}

bool Shader::link() {
    uniforms.clear();
    uniformHashSlots.fill(-1);
    uniformHashTableFull = false;
    uniforms.reserve(16);
    GL_CHECK_ERR(glLinkProgram(program));

    GLint status;
    GL_CHECK_ERR(glGetProgramiv(program, GL_LINK_STATUS, &status));
    if (status) {
        printlog("linked shader program '%s' successfully", name);
        return true;
    } else {
        char log[1024];
        GL_CHECK_ERR(glGetProgramInfoLog(program, sizeof(log), nullptr, (GLchar*)log));
        printlog("failed to link shaders for '%s': %s", name, log);
        return false;
    }
}
