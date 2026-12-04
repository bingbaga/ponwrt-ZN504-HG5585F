include $(TOPDIR)/rules.mk

PKG_NAME:=supervisord
PKG_VERSION:=0.7.6
PKG_RELEASE:=1

PKG_SOURCE:=$(PKG_NAME)-$(PKG_VERSION).tar.gz
PKG_SOURCE_VERSION:=3a1badefce3f6f92a5b6708670eb60814f96c2a2
PKG_SOURCE_URL:=https://codeload.github.com/ochinchina/supervisord/tar.gz/$(PKG_SOURCE_VERSION)?
PKG_HASH:=7b1271f69d238347f867dd4d7ef3e47452fc7158b7e316c023d920fc429923fd
PKG_BUILD_DIR:=$(BUILD_DIR)/$(PKG_NAME)-$(PKG_SOURCE_VERSION)

PKG_LICENSE:=MIT
PKG_LICENSE_FILES:=LICENSE
PKG_MAINTAINER:=OpenWrt package maintainers

PKG_BUILD_DEPENDS:=golang/host
PKG_BUILD_PARALLEL:=1
PKG_BUILD_FLAGS:=no-mips16

GO_PKG:=github.com/ochinchina/supervisord
GO_PKG_BUILD_PKG:=github.com/ochinchina/supervisord

include $(INCLUDE_DIR)/package.mk
include $(TOPDIR)/feeds/packages/lang/golang/golang-package.mk

define Package/supervisord
  SECTION:=utils
  CATEGORY:=Utilities
  TITLE:=Go process supervisor daemon
  URL:=https://github.com/ochinchina/supervisord
  DEPENDS:=$(GO_ARCH_DEPENDS)
endef

define Package/supervisord/description
  A process supervisor and control server implemented in Go.
endef

define Package/supervisord/conffiles
/etc/supervisord.conf
endef

define Package/supervisord/install
	$(call GoPackage/Package/Install/Bin,$(1))

	$(INSTALL_DIR) $(1)/etc
	$(INSTALL_CONF) ./files/supervisord.conf $(1)/etc/supervisord.conf

	$(INSTALL_DIR) $(1)/etc/init.d
	$(INSTALL_BIN) ./files/supervisord.init $(1)/etc/init.d/supervisord
endef

$(eval $(call GoBinPackage,supervisord))
$(eval $(call BuildPackage,supervisord))
