#version 450
layout(location = 0) in vec3 position;
layout(push_constant) uniform Transform {
    mat4 lightViewProjection;
    mat4 model;
} transform;

void main() {
    gl_Position = transform.lightViewProjection * transform.model * vec4(position, 1.0);
}
