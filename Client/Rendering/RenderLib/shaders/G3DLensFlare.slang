import Celestial;
import FixedFunction;

[[vk::binding(0, 0)]] ConstantBuffer<SkyBlock> sky;
[[vk::binding(1, 0)]] ConstantBuffer<ObjectBlock> object;
#ifdef WGSL
[[vk::binding(2, 1)]] Texture2D<float> depth;
#else
[[vk::binding(1, 1)]] Sampler2D<float> depth;
#endif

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
