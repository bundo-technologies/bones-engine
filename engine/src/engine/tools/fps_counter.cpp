#include "fps_counter.h"

#include <engine/time/time.h>
#include <engine/graphics/ui/text_renderer.h>

#if defined(BONES_ZIG_TOOLS)
#include "../../../zig/tools.h"
#endif

void FpsCounter::Update()
{
#if defined(BONES_ZIG_TOOLS)
	const float deltaTime = Time::GetUnscaledDeltaTime();

	// Basic FPS average calculation
	bz_tools_fps_accumulate(&m_lastFps, &m_updateCounter, deltaTime);

	const std::shared_ptr<TextRenderer> textRendererLock = m_textRenderer.lock();
	if (textRendererLock)
	{
		char shortBuffer[64];
		const size_t shortLength = bz_tools_fps_display(m_lastFps, &m_updateCounter, deltaTime, showAverage, shortBuffer, sizeof(shortBuffer));
		if (shortLength > 0)
		{
			textRendererLock->SetText("FPS: " + std::string(shortBuffer, shortLength));
		}
	}
#else
	// Basic FPS average calculation
	m_lastFps += 1 / Time::GetUnscaledDeltaTime();
	m_lastFps /= 2.0f;

	m_updateCounter -= Time::GetUnscaledDeltaTime();

	const std::shared_ptr<TextRenderer> textRendererLock = m_textRenderer.lock();
	if (textRendererLock)
	{
		if (m_updateCounter <= 0 || !showAverage)
		{
			m_updateCounter = 0.1f;

			// Simplify the fps string to avoid too many decimals
			std::string fpsString = "";
			if (showAverage)
			{
				fpsString = std::to_string(m_lastFps);
			}
			else
			{
				fpsString = std::to_string(1 / Time::GetUnscaledDeltaTime());
			}

			const size_t dotPos = fpsString.find(".");
			const std::string fpsShortString = fpsString.substr(0, dotPos + 2);
			textRendererLock->SetText("FPS: " + fpsShortString);
		}
	}
#endif
}

ReflectiveData FpsCounter::GetReflectiveData()
{
	ReflectiveData reflectedVariables;
	Reflective::AddVariable(reflectedVariables, m_textRenderer, "textRenderer");
	Reflective::AddVariable(reflectedVariables, showAverage, "showAverage");
	return reflectedVariables;
}
