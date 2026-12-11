#include "blockCirclebuf.hpp"

#include <cstdio>
#include <cstring>
#include <gtest/gtest.h>
#include <libavcodec/avcodec.h>
#include <stdexcept>

using namespace ReplayWorkbench;

TEST(BlockCirclebufTests, SimpleWriteRead) {
	BlockCirclebuf<char> cb{128};
	char const*          input{"test123"};
	cb.write(input, 8);
	char output[128]{'A'};
	cb.read(&output[0], 8);
	EXPECT_STREQ(output, input) << "input data and output data differ";
}

TEST(BlockCirclebufTests, BlockedRead) {
	BlockCirclebuf<char> cb{128};
	char                 output[128]{'A'};
	char const*          testStr{"DEADBEEF"};
	strcpy(&output[0], testStr);
	size_t readCount{cb.read(&output[0], 1)};
	EXPECT_EQ(readCount, 0);
	EXPECT_STREQ(output, testStr);
	cb = BlockCirclebuf<char>(128);
	for (size_t i{0u}; i < sizeof(output) / sizeof(char); i++) {
		output[i] = 'A';
	}
	cb.write(testStr, 1);
	readCount = cb.read(&output[0], 2);
	EXPECT_EQ(readCount, 1);
	EXPECT_EQ(output[0], 'D');
	EXPECT_EQ(output[1], 'A');
}

TEST(BlockCirclebufTests, WriteWraparound) {
	BlockCirclebuf<char> cb{2};
	char                 output[128]{'A'};
	char const*          testStr{"1234"};
	cb.write(testStr, 3);
	cb.read(&output[0], 1);
	EXPECT_EQ(output[0], '2');
}

TEST(BlockCirclebufTests, BlockSplit) {
	BlockCirclebuf<char>        cb{4};
	BlockCirclebuf<char>::BCPtr splitPtr{cb.getHead()};
	char                        output[128]{'A'};
	splitPtr.move(splitPtr.getBlock(), splitPtr.getPtr() + 2);
	splitPtr.getBlock()->split(splitPtr, cb);
	char const* testStr{"TEST"};
	cb.write(testStr, 4);
	size_t readCount{cb.read(&output[0], 4)};
	EXPECT_EQ(readCount, 4);
	EXPECT_STREQ(&output[0], testStr);
}

TEST(BlockCirclebufTests, Protect) {
	BlockCirclebuf<char> cb{4};
	cb.write("1234", 4);
	BlockCirclebuf<char>::BCPtr protectStart{
	      cb.getHead().getBlock(), cb.getHead().getBlock()->getStartPtr() + 1};
	auto protectedSection{cb.protect(protectStart, 2)};
	cb.write("5678", 4);
	EXPECT_EQ(*(protectStart.getPtr()), '2');
	EXPECT_EQ(*(protectStart.getPtr() + 1), '3');
	EXPECT_NE(cb.getTail().getPtr(), protectStart.getPtr());
}

TEST(BlockCirclebufTests, ProtectOverTip) {
	BlockCirclebuf<char> cb{10};
	cb.write("12", 2);
	BlockCirclebuf<char>::BCPtr protectStart{
	      cb.getHead().getBlock(), cb.getHead().getPtr()};
	cb.write("34", 2);
	auto protectedSection{cb.protect(protectStart, 4)};
	cb.write("AB34567890", 10);
	EXPECT_EQ(*(protectStart.getPtr()), '3');
	EXPECT_EQ(*(protectStart.getPtr() + 1), '4');
	EXPECT_EQ(*(protectStart.getPtr() + 2), 'A');
	EXPECT_EQ(*(protectStart.getPtr() + 3), 'B');
	std::array<char, 10u> readResult{};
	EXPECT_EQ(cb.read(readResult.data(), 10u), 6u);
	EXPECT_STREQ(readResult.data(), "567890");
	EXPECT_EQ(cb.read(readResult.data(), 10u), 0u);
	EXPECT_STREQ(readResult.data(), "567890");
	cb.write("CDEFGHIJKL", 10u);
	EXPECT_EQ(cb.read(readResult.data(), 10u), 6u);
	EXPECT_STREQ(readResult.data(), "GHIJKL");
	EXPECT_EQ(cb.read(readResult.data(), 10u), 0u);
	EXPECT_STREQ(readResult.data(), "GHIJKL");
}

TEST(BlockCirclebufTests, ReadProtectedOnce) {
	BlockCirclebuf<char> cb{10u};
	cb.write("12", 2u);
	BlockCirclebuf<char>::BCPtr protectStart{
	      cb.getHead().getBlock(), cb.getHead().getPtr()};
	cb.write("34", 2u);
	auto protectedSection{cb.protect(protectStart, 4u)};
	cb.write("AB", 2u);
	std::array<char, 10u> readResult{};
	EXPECT_EQ(cb.read(readResult.data(), 10u), 6u);
	EXPECT_STREQ(readResult.data(), "1234AB");
	EXPECT_EQ(cb.read(readResult.data(), 10u), 0u);
	EXPECT_STREQ(readResult.data(), "1234AB");
	cb.write("34567890", 8u);
	EXPECT_EQ(*(protectStart.getPtr()), '3');
	EXPECT_EQ(*(protectStart.getPtr() + 1), '4');
	EXPECT_EQ(*(protectStart.getPtr() + 2), 'A');
	EXPECT_EQ(*(protectStart.getPtr() + 3), 'B');
	EXPECT_EQ(cb.read(readResult.data(), 10u), 6u);
	EXPECT_STREQ(readResult.data(), "567890");
	EXPECT_EQ(cb.read(readResult.data(), 10u), 0u);
	EXPECT_STREQ(readResult.data(), "567890");
}

TEST(BlockCirclebufTests, OverlappingPS) {
	BlockCirclebuf<char> cb{20u};
	cb.write("ABCD EFGH IJKL MNOP ", 20u);
	BlockCirclebuf<char>::BCPtr firstProtectStart{
	      cb.getTail().getBlock(), cb.getTail().getPtr() + 5u};
	BlockCirclebuf<char>::BCPtr secondProtectStart{
	      cb.getTail().getBlock(), cb.getTail().getPtr() + 7u};
	cb.protect(firstProtectStart, 10u);
	cb.protect(secondProtectStart, 10u);

	std::array<char, 21u> readResult{};
	EXPECT_EQ(cb.read(readResult.data(), 20u), 20u);
	EXPECT_STREQ(readResult.data(), "ABCD EFGH IJKL MNOP ");

	cb.write("12345678901234567890", 20u);

	std::string_view firstExpected{"EFGH IJKL "};
	std::size_t      numRead{0u};
	auto             currentBlock{firstProtectStart.getBlock()};
	while (numRead < 10u) {
		for (std::size_t i = 0u; i < currentBlock->getLength(); ++i) {
			EXPECT_EQ((*(currentBlock->getStartPtr() + i)),
			          (firstExpected.at(numRead++)));
		}
		currentBlock = currentBlock->getLogicalNext();
	}

	std::string_view secondExpected{"GH IJKL MN"};
	currentBlock = secondProtectStart.getBlock();
	numRead      = 0u;
	while (numRead < 10u) {
		for (std::size_t i = 0u; i < currentBlock->getLength(); ++i) {
			EXPECT_EQ((*(currentBlock->getStartPtr() + i)),
			          (secondExpected.at(numRead++)));
		}
		currentBlock = currentBlock->getLogicalNext();
	}

	std::fill(readResult.begin(), readResult.end(), 0u);
	EXPECT_EQ(cb.read(readResult.data(), 20u), 8u);
	EXPECT_STREQ(readResult.data(), "34567890");
}

TEST(BlockCirclebufTests, ReverseOverlappingPS) {
	BlockCirclebuf<char> cb{20u};
	cb.write("ABCD EFGH IJKL MNOP ", 20u);
	BlockCirclebuf<char>::BCPtr firstProtectStart{
	      cb.getTail().getBlock(), cb.getTail().getPtr() + 7u};
	BlockCirclebuf<char>::BCPtr secondProtectStart{
	      cb.getTail().getBlock(), cb.getTail().getPtr() + 5u};
	cb.protect(firstProtectStart, 10u);
	cb.protect(secondProtectStart, 10u);

	std::array<char, 21u> readResult{};
	EXPECT_EQ(cb.read(readResult.data(), 20u), 20u);
	EXPECT_STREQ(readResult.data(), "ABCD EFGH IJKL MNOP ");

	cb.write("12345678901234567890", 20u);

	std::size_t      numRead{0u};
	std::string_view firstExpected{"GH IJKL MN"};
	auto             currentBlock{firstProtectStart.getBlock()};
	while (numRead < 10u) {
		for (std::size_t i = 0u; i < currentBlock->getLength(); ++i) {
			EXPECT_EQ((*(currentBlock->getStartPtr() + i)),
			          (firstExpected.at(numRead++)));
		}
		currentBlock = currentBlock->getLogicalNext();
	}

	std::string_view secondExpected{"EFGH IJKL "};
	currentBlock = secondProtectStart.getBlock();
	numRead      = 0u;
	while (numRead < 10u) {
		for (std::size_t i = 0u; i < currentBlock->getLength(); ++i) {
			EXPECT_EQ((*(currentBlock->getStartPtr() + i)),
			          (secondExpected.at(numRead++)));
		}
		currentBlock = currentBlock->getLogicalNext();
	}

	std::fill(readResult.begin(), readResult.end(), 0u);
	EXPECT_EQ(cb.read(readResult.data(), 20u), 8u);
	EXPECT_STREQ(readResult.data(), "34567890");
}

TEST(BlockCirclebufTests, NonContiguousPS) {
	BlockCirclebuf<char>        cb{20u};
	BlockCirclebuf<char>::BCPtr firstProtectStart{
	      cb.getHead().getBlock(), cb.getHead().getPtr() + 7u};
	BlockCirclebuf<char>::BCPtr secondProtectStart{
	      cb.getHead().getBlock(), cb.getHead().getPtr() + 3u};
	cb.write("ABCD EFGH ", 10u);
	auto firstRes{cb.protect(firstProtectStart, 5u)};
	cb.write("IJKL MNOP ", 10u);
	cb.write("abcd efgh ijkl ", 15u);
	auto secondRes{cb.protect(secondProtectStart, 10u)};
	cb.write("QRST UVWX YZqr stuv ", 20u);

	std::size_t      numRead{0u};
	std::string_view firstExpected{"GH IJ"};
	auto             currentBlock{firstProtectStart.getBlock()};
	while (numRead < 5u) {
		for (std::size_t i = 0u; i < currentBlock->getLength(); ++i) {
			EXPECT_EQ((*(currentBlock->getStartPtr() + i)),
			          (firstExpected.at(numRead++)));
		}
		currentBlock = currentBlock->getLogicalNext();
	}

	std::string_view secondExpected{"d efgh ijk"};
	currentBlock = secondProtectStart.getBlock();
	numRead      = 0u;
	while (numRead < 10u) {
		for (std::size_t i = 0u; i < currentBlock->getLength(); ++i) {
			EXPECT_EQ((*(currentBlock->getStartPtr() + i)),
			          (secondExpected.at(numRead++)));
		}
		currentBlock = currentBlock->getLogicalNext();
	}

	std::array<char, 5u> readResult{};
	EXPECT_EQ(cb.read(readResult.data(), 20u), 5u);
	EXPECT_STREQ(readResult.data(), "stuv ");
}

TEST(BlockCirclebufTests, Unprotect) {
	BlockCirclebuf<char> cb{4};
	cb.write("1234", 4);
	BlockCirclebuf<char>::BCPtr protectStart{
	      cb.getHead().getBlock(), cb.getHead().getBlock()->getStartPtr() + 1};
	auto protectedSection{cb.protect(protectStart, 2)};
	cb.write("5678", 4);
	EXPECT_EQ(*(protectStart.getPtr()), '2');
	EXPECT_EQ(*(protectStart.getPtr() + 1), '3');
	EXPECT_NE(cb.getTail().getPtr(), protectStart.getPtr());
	cb.release(protectedSection->startBlock);

	cb.write("ABCD", 4u);
	std::array<char, 5u> readResult{};
	EXPECT_EQ(cb.read(readResult.data(), 4u), 4u);
	EXPECT_STREQ(readResult.data(), "ABCD");
}

TEST(BlockCirclebufTests, OverlappingUnprotect) {
	BlockCirclebuf<char> cb{20u};
	cb.write("ABCD EFGH IJKL MNOP ", 20u);
	BlockCirclebuf<char>::BCPtr firstProtectStart{
	      cb.getTail().getBlock(), cb.getTail().getPtr() + 5u};
	BlockCirclebuf<char>::BCPtr secondProtectStart{
	      cb.getTail().getBlock(), cb.getTail().getPtr() + 7u};
	cb.protect(firstProtectStart, 10u);
	cb.protect(secondProtectStart, 10u);

	std::array<char, 21u> readResult{};
	EXPECT_EQ(cb.read(readResult.data(), 20u), 20u);
	EXPECT_STREQ(readResult.data(), "ABCD EFGH IJKL MNOP ");

	cb.write("12345678901234567890", 20u);

	std::string_view firstExpected{"EFGH IJKL "};
	std::size_t      numRead{0u};
	auto             currentBlock{firstProtectStart.getBlock()};
	while (numRead < 10u) {
		for (std::size_t i = 0u; i < currentBlock->getLength(); ++i) {
			EXPECT_EQ((*(currentBlock->getStartPtr() + i)),
			          (firstExpected.at(numRead++)));
		}
		currentBlock = currentBlock->getLogicalNext();
	}

	std::string_view secondExpected{"GH IJKL MN"};
	currentBlock = secondProtectStart.getBlock();
	numRead      = 0u;
	while (numRead < 10u) {
		for (std::size_t i = 0u; i < currentBlock->getLength(); ++i) {
			EXPECT_EQ((*(currentBlock->getStartPtr() + i)),
			          (secondExpected.at(numRead++)));
		}
		currentBlock = currentBlock->getLogicalNext();
	}

	std::fill(readResult.begin(), readResult.end(), 0u);
	EXPECT_EQ(cb.read(readResult.data(), 20u), 8u);
	EXPECT_STREQ(readResult.data(), "34567890");

	cb.release(secondProtectStart.getBlock());
	cb.write("abcd efgh ijkl mnop ", 20u);
	std::fill(readResult.begin(), readResult.end(), 0u);
	EXPECT_EQ(cb.read(readResult.data(), 20u), 10u);
	EXPECT_STREQ(readResult.data(), "ijkl mnop ");

	std::fill(readResult.begin(), readResult.end(), 0u);
	std::memcpy(readResult.data(), firstProtectStart.getPtr(), 10u);
	EXPECT_STREQ(readResult.data(), firstExpected.data());
}

TEST(BlockCirclebufTests, NonContiguousUnprotect) {
	BlockCirclebuf<char>        cb{20u};
	BlockCirclebuf<char>::BCPtr firstProtectStart{
	      cb.getHead().getBlock(), cb.getHead().getPtr() + 7u};
	BlockCirclebuf<char>::BCPtr secondProtectStart{
	      cb.getHead().getBlock(), cb.getHead().getPtr() + 3u};
	cb.write("ABCD EFGH ", 10u);
	auto firstRes{cb.protect(firstProtectStart, 5u)};
	cb.write("IJKL MNOP ", 10u);
	cb.write("abcd efgh ijkl ", 15u);
	auto secondRes{cb.protect(secondProtectStart, 10u)};
	cb.write("QRST UVWX YZqr stuv ", 20u);

	std::size_t      numRead{0u};
	std::string_view firstExpected{"GH IJ"};
	auto             currentBlock{firstProtectStart.getBlock()};
	while (numRead < 5u) {
		for (std::size_t i = 0u; i < currentBlock->getLength(); ++i) {
			EXPECT_EQ((*(currentBlock->getStartPtr() + i)),
			          (firstExpected.at(numRead++)));
		}
		currentBlock = currentBlock->getLogicalNext();
	}

	std::string_view secondExpected{"d efgh ijk"};
	currentBlock = secondProtectStart.getBlock();
	numRead      = 0u;
	while (numRead < 10u) {
		for (std::size_t i = 0u; i < currentBlock->getLength(); ++i) {
			EXPECT_EQ((*(currentBlock->getStartPtr() + i)),
			          (secondExpected.at(numRead++)));
		}
		currentBlock = currentBlock->getLogicalNext();
	}

	std::array<char, 20u> readResult{};
	EXPECT_EQ(cb.read(readResult.data(), 20u), 5u);
	EXPECT_STREQ(readResult.data(), "stuv ");

	cb.release(firstProtectStart.getBlock());

	cb.write("QWER TYUI OPAS DFGH ", 20u);
	std::fill(readResult.begin(), readResult.end(), 0);
	EXPECT_EQ(cb.read(readResult.data(), 20u), 10u);
	EXPECT_STREQ(readResult.data(), "OPAS DFGH ");

	currentBlock = secondProtectStart.getBlock();
	numRead      = 0u;
	while (numRead < 10u) {
		for (std::size_t i = 0u; i < currentBlock->getLength(); ++i) {
			EXPECT_EQ((*(currentBlock->getStartPtr() + i)),
			          (secondExpected.at(numRead++)));
		}
		currentBlock = currentBlock->getLogicalNext();
	}
}

TEST(BlockCirclebufTests, BCPtrOutOfRange) {
	BlockCirclebuf<char>        cb{20u};
	BlockCirclebuf<char>::BCPtr head{cb.getHead()};
	EXPECT_THROW(
	      (BlockCirclebuf<char>::BCPtr{head.getBlock(), head.getPtr() + 21}),
	      std::out_of_range);
	EXPECT_THROW(
	      (BlockCirclebuf<char>::BCPtr{head.getBlock(), head.getPtr() - 1}),
	      std::out_of_range);
}

//TEST(BlockCirclebufTests, OverlapStart) {
//	BlockCirclebuf<char>        cb{20u};
//	BlockCirclebuf<char>::BCPtr reservationAStart{
//	      cb.getHead().getBlock(), cb.getHead().getPtr() + 5u};
//	BlockCirclebuf<char>::BCPtr reservationBStart{
//	      cb.getHead().getBlock(), cb.getHead().getPtr() + 3u};
//	cb.write("ABCD EFGH ", 10u);
//	auto reservationA{cb.protect(reservationAStart, 10u)};
//	auto reservationB{cb.protect(reservationBStart, 10u)};
//}

TEST(BlockCirclebufTests, OverlapEnd) {
	BlockCirclebuf<char>        cb{20u};
	BlockCirclebuf<char>::BCPtr reservationAStart{
	      cb.getHead().getBlock(), cb.getHead().getPtr() + 5u};
	BlockCirclebuf<char>::BCPtr reservationBStart{
	      cb.getHead().getBlock(), cb.getHead().getPtr() + 7u};
	cb.write("ABCD EFGH ", 10u);
	auto reservationA{cb.protect(reservationAStart, 10u)};
	auto reservationB{cb.protect(reservationBStart, 10u)};
}

TEST(BlockCirclebufTests, Nested) {
	BlockCirclebuf<char>        cb{20u};
	BlockCirclebuf<char>::BCPtr reservationAStart{
	      cb.getHead().getBlock(), cb.getHead().getPtr() + 5u};
	BlockCirclebuf<char>::BCPtr reservationBStart{
	      cb.getHead().getBlock(), cb.getHead().getPtr() + 8u};
	BlockCirclebuf<char>::BCPtr reservationCStart{
	      cb.getHead().getBlock(), cb.getHead().getPtr() + 6u};
	cb.write("ABCD EFGH ", 10u);
	auto reservationA{cb.protect(reservationAStart, 10u)};
	auto reservationB{cb.protect(reservationBStart, 10u)};
	auto reservationC{cb.protect(reservationCStart, 10u)};
}

// TEST(BlockCirclebufTest, ContrivedTest1) {
//	BlockCirclebuf<char>        cb{20u};
//	BlockCirclebuf<char>::BCPtr reservationAStart{
//	      cb.getHead().getBlock(), cb.getHead().getPtr() + 5u};
//	BlockCirclebuf<char>::BCPtr reservationBStart{
//	      cb.getHead().getBlock(), cb.getHead().getPtr() + 8u};
//	BlockCirclebuf<char>::BCPtr reservationCStart{
//	      cb.getHead().getBlock(), cb.getHead().getPtr() + 7u};
//	cb.write("ABCD EFGH ", 10u);
//	auto reservationA{cb.protect(reservationAStart, 10u)};
//	auto reservationC{cb.protect(reservationCStart, 6u)};
//	auto reservationB{cb.protect(reservationBStart, 3u)};
//}
