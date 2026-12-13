public enum Compare : uint
{
	Never,
	Less,
	Equal,
	LessEqual,
	Greater,
	NotEqual,
	GreaterEqual,
	Always,
}

public bool alphaTest(Compare function, float reference, float alpha)
{
	switch (function)
	{
	case Compare.Never:
		return false;
	case Compare.Less:
		return alpha < reference;
	case Compare.Equal:
		return alpha == reference;
	case Compare.LessEqual:
		return alpha <= reference;
	case Compare.Greater:
		return alpha > reference;
	case Compare.NotEqual:
		return alpha != reference;
	case Compare.GreaterEqual:
		return alpha >= reference;
	default:
		return true;
	}
}
