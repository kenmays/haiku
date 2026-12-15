/*
 * Copyright 2026, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */


#include "ModeTransitionPolicy.h"

#include <TestSuiteAddon.h>
#include <cppunit/TestFixture.h>
#include <cppunit/extensions/HelperMacros.h>


class ModeTransitionPolicyTest : public CppUnit::TestFixture {
	CPPUNIT_TEST_SUITE(ModeTransitionPolicyTest);
	CPPUNIT_TEST(FailureRequiresPreviousModeAndSuccessfulRollback);
	CPPUNIT_TEST(InvalidModeNeverFallsBackToScanout);
	CPPUNIT_TEST(ValidModeUsesBackBufferOnlyWhenAvailable);
	CPPUNIT_TEST(BackBufferMustMatchModeDimensions);
	CPPUNIT_TEST(FramebufferConfigMustHaveMappingAndPitch);
	CPPUNIT_TEST(MinimumPitchCalculationRejectsOverflow);
	CPPUNIT_TEST_SUITE_END();

public:
	void FailureRequiresPreviousModeAndSuccessfulRollback()
	{
		CPPUNIT_ASSERT(!ModeTransitionPolicy::IsUsableAfterFailure(false,
			false));
		CPPUNIT_ASSERT(!ModeTransitionPolicy::IsUsableAfterFailure(false,
			true));
		CPPUNIT_ASSERT(!ModeTransitionPolicy::IsUsableAfterFailure(true,
			false));
		CPPUNIT_ASSERT(ModeTransitionPolicy::IsUsableAfterFailure(true,
			true));
	}

	void InvalidModeNeverFallsBackToScanout()
	{
		CPPUNIT_ASSERT(ModeTransitionPolicy::ShouldUseBackBuffer(false,
			false));
		CPPUNIT_ASSERT(ModeTransitionPolicy::ShouldUseBackBuffer(false,
			true));
		CPPUNIT_ASSERT(!ModeTransitionPolicy::CanExposeBackBuffer(false,
			false));
		CPPUNIT_ASSERT(!ModeTransitionPolicy::CanExposeBackBuffer(false,
			true));
	}

	void ValidModeUsesBackBufferOnlyWhenAvailable()
	{
		CPPUNIT_ASSERT(!ModeTransitionPolicy::ShouldUseBackBuffer(true,
			false));
		CPPUNIT_ASSERT(ModeTransitionPolicy::ShouldUseBackBuffer(true,
			true));
		CPPUNIT_ASSERT(!ModeTransitionPolicy::CanExposeBackBuffer(true,
			false));
		CPPUNIT_ASSERT(ModeTransitionPolicy::CanExposeBackBuffer(true,
			true));
	}
	void BackBufferMustMatchModeDimensions()
	{
		CPPUNIT_ASSERT(ModeTransitionPolicy::IsBackBufferCompatible(true,
			1920, 1080, 1920, 1080));
		CPPUNIT_ASSERT(!ModeTransitionPolicy::IsBackBufferCompatible(false,
			1920, 1080, 1920, 1080));
		CPPUNIT_ASSERT(!ModeTransitionPolicy::IsBackBufferCompatible(true,
			1280, 720, 1920, 1080));
		CPPUNIT_ASSERT(!ModeTransitionPolicy::IsBackBufferCompatible(true,
			1920, 720, 1920, 1080));
	}

	void FramebufferConfigMustHaveMappingAndPitch()
	{
		CPPUNIT_ASSERT(ModeTransitionPolicy::IsFrameBufferConfigUsable(true,
			7680, 7680));
		CPPUNIT_ASSERT(ModeTransitionPolicy::IsFrameBufferConfigUsable(true,
			8192, 7680));
		CPPUNIT_ASSERT(!ModeTransitionPolicy::IsFrameBufferConfigUsable(true,
			7679, 7680));
		CPPUNIT_ASSERT(!ModeTransitionPolicy::IsFrameBufferConfigUsable(false,
			7680, 7680));
		CPPUNIT_ASSERT(!ModeTransitionPolicy::IsFrameBufferConfigUsable(true,
			7680, 0));
	}

	void MinimumPitchCalculationRejectsOverflow()
	{
		uint32 minimumBytesPerRow = 0;
		CPPUNIT_ASSERT(ModeTransitionPolicy::CalculateMinimumBytesPerRow(
			1920, 4, 1, 1, minimumBytesPerRow));
		CPPUNIT_ASSERT_EQUAL((uint32)7680, minimumBytesPerRow);

		// Packed 1-bit pixels: nine pixels occupy two one-byte chunks.
		CPPUNIT_ASSERT(ModeTransitionPolicy::CalculateMinimumBytesPerRow(
			9, 1, 8, 4, minimumBytesPerRow));
		CPPUNIT_ASSERT_EQUAL((uint32)4, minimumBytesPerRow);

		// Three 24-bit pixels need nine bytes, rounded to four-byte rows.
		CPPUNIT_ASSERT(ModeTransitionPolicy::CalculateMinimumBytesPerRow(
			3, 3, 1, 4, minimumBytesPerRow));
		CPPUNIT_ASSERT_EQUAL((uint32)12, minimumBytesPerRow);

		CPPUNIT_ASSERT(!ModeTransitionPolicy::CalculateMinimumBytesPerRow(
			0, 4, 1, 1, minimumBytesPerRow));
		CPPUNIT_ASSERT(!ModeTransitionPolicy::CalculateMinimumBytesPerRow(
			1920, 0, 1, 1, minimumBytesPerRow));
		CPPUNIT_ASSERT(!ModeTransitionPolicy::CalculateMinimumBytesPerRow(
			1920, 4, 0, 1, minimumBytesPerRow));
		CPPUNIT_ASSERT(!ModeTransitionPolicy::CalculateMinimumBytesPerRow(
			1920, 4, 1, 0, minimumBytesPerRow));
		CPPUNIT_ASSERT(!ModeTransitionPolicy::CalculateMinimumBytesPerRow(
			(uint32)-1, 4, 1, 1, minimumBytesPerRow));
	}

};


CPPUNIT_TEST_SUITE_NAMED_REGISTRATION(ModeTransitionPolicyTest,
	getTestSuiteName());
