#pragma once
#include <asio.hpp>
#include <stdexcept>
#include "config.h"

#undef ECHO

static inline asio::ip::address_v4 bindAddress()
{
	const std::string address = getConfig("BIND_ADDRESS");
	if (address.empty())
		return asio::ip::address_v4::any();
	std::error_code ec;
	const auto parsed = asio::ip::make_address_v4(address, ec);
	if (ec)
		throw std::runtime_error("BIND_ADDRESS is not an address: '" + address + "'");
	return parsed;
}

#if ASIO_VERSION < 102900
namespace asio::placeholders
{
static inline constexpr auto& error = std::placeholders::_1;
static inline constexpr auto& bytes_transferred = std::placeholders::_2;
}
#endif
