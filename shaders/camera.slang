struct Camera
{
    column_major float4x4 viewProjection;
};

[[vk::binding(0, 0)]] ConstantBuffer<Camera> camera;

public float4 worldToClip(float3 position)
{
    return mul(camera.viewProjection, float4(position, 1.0));
}
