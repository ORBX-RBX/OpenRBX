int majorAxis(float3 direction)
{
	float3 magnitude = abs(direction);

	if (magnitude.x >= magnitude.y && magnitude.x >= magnitude.z)
	{
		return 0;
	}

	return magnitude.y >= magnitude.z ? 1 : 2;
}

float3 toFace(float3 value, int axis)
{
	if (axis == 0)
	{
		return value.yzx;
	}

	if (axis == 1)
	{
		return value.xzy;
	}

	return value;
}

float3 fromFace(float3 value, int axis)
{
	if (axis == 0)
	{
		return value.zxy;
	}

	if (axis == 1)
	{
		return value.xzy;
	}

	return value;
}

float3 clampToFace(float3 face, int axis, uint size)
{
	float limit = 1.0 - 1.0 / float(max(size, 1u));
	float2 coordinate = clamp(face.xy / abs(face.z), -limit, limit);

	return fromFace(float3(coordinate, sign(face.z)), axis);
}

float3 horizontalDerivative(float3 value)
{
	__target_switch
	{
	case spirv:
		return spirv_asm { result:$$float3 = OpDPdx $value };
	default:
		return ddx(value);
	}
}

float3 verticalDerivative(float3 value)
{
	__target_switch
	{
	case spirv:
		return spirv_asm { result:$$float3 = OpDPdy $value };
	default:
		return ddy(value);
	}
}

public float4 sampleSeamed(SamplerCube map, float3 direction)
{
	uint width;
	uint height;
	uint levels;

	map.GetDimensions(0, width, height, levels);

	int axis = majorAxis(direction);
	float3 face = toFace(direction, axis);
	float3 right = toFace(horizontalDerivative(direction), axis);
	float3 down = toFace(verticalDerivative(direction), axis);
	float2 horizontal = right.xy - face.xy * right.z / face.z;
	float2 vertical = down.xy - face.xy * down.z / face.z;
	float footprint = max(length(horizontal), length(vertical)) * 0.5 / abs(face.z);
	float level = clamp(log2(footprint * float(width)), 0.0, float(levels - 1));
	float lower = floor(level);
	float upper = min(lower + 1.0, float(levels - 1));
	float4 color = map.SampleLevel(clampToFace(face, axis, width >> uint(lower)), lower);

	if (level > lower)
	{
		float4 next = map.SampleLevel(clampToFace(face, axis, width >> uint(upper)), upper);

		color = lerp(color, next, level - lower);
	}

	return color;
}
