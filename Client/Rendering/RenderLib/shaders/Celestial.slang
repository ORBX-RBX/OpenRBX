import FixedFunction;

public enum Occlusion : uint
{
	None,
	Fraction,
	Attenuation,
}

public struct SkyBlock
{
	public float4 color;
	public float pointScale;
	public float brightness;
	public Occlusion occlusion;
	public int3 sunColumn;
	public int3 sunRow;
};

public interface IDepthBuffer
{
	float load(int2 pixel);
}

public VertexOutput flareVertex<T : IDepthBuffer>(SkyBlock sky, ObjectBlock object, T depthBuffer, ImmediateVertex input)
{
	int visible = 0;
	float depth = 0.0;

	for (int x = 0; x < 3; x++)
	{
		for (int y = 0; y < 3; y++)
		{
			int2 pixel = int2(sky.sunColumn[x], sky.sunRow[y]);

			if (all(pixel >= 0) && all(pixel < int2(object.viewport)))
			{
				depth = depthBuffer.load(pixel);
			}

			visible += depth > 0.99999 ? 1 : 0;
		}
	}

	float fraction = visible / 9.0;
	float4 color = input.color;

	if (sky.occlusion == Occlusion.Fraction)
	{
		color.rgb *= fraction;
	}
	else if (sky.occlusion == Occlusion.Attenuation)
	{
		float centered = 2.0 * fraction - 1.0;
		color *= 1.0 - centered * centered;
	}

	VertexOutput output;
	output.position = visible > 0 ? mul(object.modelViewProjection, input.position) : float4(0.0, 0.0, -1.0, 1.0);
	output.color = saturate(color);
	output.specular = float3(0.0);
	output.uv = input.uv;
	output.reflection = float3(0.0);
	return output;
}
