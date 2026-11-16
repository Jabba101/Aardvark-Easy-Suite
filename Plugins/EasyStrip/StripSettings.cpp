#include "StripSettings.h"

namespace
{
    juce::File& testFile()
    {
        static juce::File file;
        return file;
    }

    juce::File& soloTestFile()
    {
        static juce::File file;
        return file;
    }

    std::unique_ptr<juce::PropertiesFile> openFile (bool solo = false)
    {
        auto& test = solo ? soloTestFile() : testFile();
        if (test != juce::File())
            return std::make_unique<juce::PropertiesFile> (test, juce::PropertiesFile::Options());

        juce::PropertiesFile::Options options;
        options.applicationName     = solo ? "Easy Plugins" : "Easy Strip";
        options.folderName          = "Aardvark Easy Suite";
        options.filenameSuffix      = ".settings";
        options.osxLibrarySubFolder = "Application Support";
        return std::make_unique<juce::PropertiesFile> (options);
    }
}

void StripSettings::useFileForTesting (const juce::File& file)
{
    testFile() = file;
}

StripSettings StripSettings::load()
{
    StripSettings s;
    auto file = openFile();
    s.scale     = juce::jlimit (0.5f, 2.0f, (float) file->getDoubleValue ("scale", s.scale));
    s.skin      = juce::jlimit (0, 1, file->getIntValue ("skin", s.skin));
    s.ticker    = file->getBoolValue ("ticker", s.ticker);
    s.meterZero = juce::jlimit (0, 1, file->getIntValue ("meterZero", s.meterZero));
    s.dim       = juce::jlimit (0, 2, file->getIntValue ("dim", s.dim));
    s.lufsMeter = file->getBoolValue ("lufsMeter", s.lufsMeter);
    s.rest = file->getBoolValue ("rest", s.rest);
    return s;
}

void StripSettings::save() const
{
    auto file = openFile();
    file->setValue ("scale", (double) scale);
    file->setValue ("skin", skin);
    file->setValue ("ticker", ticker);
    file->setValue ("meterZero", meterZero);
    file->setValue ("dim", dim);
    file->setValue ("lufsMeter", lufsMeter);
    file->setValue ("rest", rest);
    file->saveIfNeeded();
}

//==============================================================================
void SoloSettings::useFileForTesting (const juce::File& file)
{
    soloTestFile() = file;
}

SoloSettings SoloSettings::load()
{
    SoloSettings s;
    auto file = openFile (true);
    s.scale  = juce::jlimit (0.5f, 2.0f, (float) file->getDoubleValue ("scale", s.scale));
    s.skin   = juce::jlimit (0, 1, file->getIntValue ("skin", s.skin));
    s.ticker = file->getBoolValue ("ticker", s.ticker);
    s.dim    = juce::jlimit (0, 2, file->getIntValue ("dim", s.dim));
    return s;
}

void SoloSettings::save() const
{
    auto file = openFile (true);
    file->setValue ("scale", (double) scale);
    file->setValue ("skin", skin);
    file->setValue ("ticker", ticker);
    file->setValue ("dim", dim);
    file->saveIfNeeded();
}
