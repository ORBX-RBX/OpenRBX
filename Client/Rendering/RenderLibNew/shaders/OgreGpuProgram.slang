import OgreFixedFunction;

static const uint programConstantCount = 63;

struct ProgramBlock
{
	float4 constant[programConstantCount];
	float2 pixelOffset;
};

[[vk::binding(0, 0)]] ConstantBuffer<ProgramBlock> program;
[[vk::binding(1, 0)]] ConstantBuffer<ObjectBlock> object;

struct ProgramVertex
{
	[[vk::location(0)]] float4 position : POSITION;
	[[vk::location(4)]] float4 texCoord0 : TEXCOORD0;
};

VertexOutput programOutput(float4 position)
{
	VertexOutput output;
	output.position = float4(dot(program.constant[0], position), dot(program.constant[1], position), dot(program.constant[2], position), dot(program.constant[3], position));
	output.position.xy += program.pixelOffset * output.position.w;
	output.diffuse = float4(1.0);
	output.specular = float4(0.0);
	output.texCoord0 = float2(0.0);
	output.texCoord1 = float2(0.0);
	output.pointSize = object.pointSize;
	return output;
}

[shader("vertex")]
VertexOutput vertexShadowExtrudePointLight(ProgramVertex input)
{
	float4 light = program.constant[4];
	float4 direction = float4(input.position.xyz - light.xyz, 0.0);
	return programOutput(input.texCoord0.x * light + direction);
}

[shader("vertex")]
VertexOutput vertexShadowExtrudeDirLight(ProgramVertex input)
{
	float4 light = program.constant[4];
	return programOutput(input.texCoord0.x * (input.position + light) - light);
}

[shader("vertex")]
VertexOutput vertexShadowExtrudePointLightFinite(ProgramVertex input)
{
	float4 light = program.constant[4];
	float distance = (1.0 - input.texCoord0.x) * program.constant[5].x;
	float3 direction = input.position.xyz - light.xyz;
	direction *= rsqrt(dot(direction, direction));
	return programOutput(float4(distance * direction + input.position.xyz, 1.0));
}

[shader("vertex")]
VertexOutput vertexShadowExtrudeDirLightFinite(ProgramVertex input)
{
	float4 light = program.constant[4];
	float distance = (1.0 - input.texCoord0.x) * program.constant[5].x;
	return programOutput(float4(-distance * light.xyz + input.position.xyz, 1.0));
}
