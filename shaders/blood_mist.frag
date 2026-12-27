#version 330 core
in vec2 vUV;
flat in float vOpacity;
flat in float vKind;
flat in float vDry;
uniform sampler2D uBloodMask;
uniform vec3 uColor;
out vec4 fragColor;
void main() {
    vec4 masks = texture(uBloodMask,vUV);
    float alpha = min(1.0,masks.r*(vKind!=0.0 ? 2.5 : 1.0))*vOpacity;
    if (vKind >= 3.0) alpha = (vKind==3.0 ? masks.g : vKind==4.0 ? masks.b : masks.a)*vOpacity;
    if (vKind==0.0) alpha = min(1.0,alpha*1.3);
    if (vKind==-2.0) {
        float radius = length(vUV*2.0-1.0);
        alpha = (1.0-smoothstep(.01,.085,abs(radius-.82)))*vOpacity;
    }
    if (alpha < .004) discard;
    vec3 color = uColor*(vKind==2.0 ? .55 : 1.0);
    if (vKind < 0.0) color = vec3(.52,.77,.84)*(uColor.r/.235);
    if (vKind >= 3.0) color *= mix(vec3(.64,.83,.72),vec3(.18,.48,.31),vDry);
    vec3 srgb = mix(12.92*color,1.055*pow(color,vec3(1.0/2.4))-.055,
                    step(vec3(.0031308),color));
    fragColor = vec4(srgb,alpha);
}
