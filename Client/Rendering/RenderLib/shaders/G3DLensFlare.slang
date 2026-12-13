import Celestial;
import FixedFunction;

[[vk::binding(0, 0)]] ConstantBuffer<SkyBlock> sky;
[[vk::binding(1, 0)]] ConstantBuffer<ObjectBlock> object;
[[vk::binding(1, 1)]] Sampler2D<float> depth;

struct DepthBuffer : IDepthBuffer
{
	float load(int2 pixel)
	{
		return depth.Load(int3(pixel, 0));
	}
}

[shader("vertex")]
VertexOutput vertexFlare(ImmediateVertex input)
{
	return flareVertex(sky, object, DepthBuffer(), input);
}
