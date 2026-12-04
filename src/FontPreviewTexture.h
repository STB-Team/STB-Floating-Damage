#pragma once

#include <string_view>
#include <vector>
#include <string>

namespace FontPreviewTexture
{
	struct Image
	{
		void* texture{};  // ID3D11ShaderResourceView, заимствован из кеша.
		float widthEm{}, heightEm{};
	};

	// Белая маска образца, цвет и размер задает ImGui.
	Image Get(std::string_view family, unsigned style, const std::vector<std::string>& libraries,
		std::string_view sample);
	// Вызывается при повторном сканировании. Старые ресурсы живут до следующего кадра меню.
	void Invalidate();
}
