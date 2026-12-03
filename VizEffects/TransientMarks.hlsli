// Distance is measured along the surface of each scene. A mark is born
// at its emitter on the attack frame and continues travelling after release.
float passingMark(float distance, float4 hits, float speed, float width) {
    float2 age = hits.xz;
    float2 d = (distance - age * speed) / width;
    float2 gain = hits.yw * exp2(-age * 2.3);
    return dot(gain, rcp(1 + d * d));
}
