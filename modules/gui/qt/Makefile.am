guidir = $(pluginsdir)/gui
gui_LTLIBRARIES =
gui_PLUGINS =
gui_RPATH =

noinst_LTLIBRARIES =
if ENABLE_QT
noinst_LTLIBRARIES += libqt_addon_host.la
endif
if HAVE_PARTIAL_LINKING
noinst_LTLIBRARIES += $(gui_PLUGINS)
else
gui_LTLIBRARIES += $(gui_PLUGINS)
gui_RPATH += -rpath '$(guidir)'
endif


## Howto
# For each Q_OBJECT:
#   - Add *.moc.cpp to nodist_..._SOURCES
#   - Add *.cpp to ..._SOURCES
#   - Add *.hpp to ..._SOURCES
# For each UI
#   - Add *.ui to ..._UI
#   - Add *.h to nodist_..._SOURCES
# For each resource (icon, png, ...)
#   - Add it to DEPS_res
# For each qml and js resource
#   - Add it to ..._QML

CLEANFILES =

include ../../common.am

# Generate vlc_modules_list for Qt plugins
include ../../modulelist.mk

SUFFIXES += .ui .h .hpp .moc.cpp .qml .js .mjs .moc
EXTRA_DIST = qt6.pro scripts
vlc_qt_libs = $(QT_LIBS) $(LIBZ)
RCC_EXTRA_PARAMS =

# The bundled add-ons; see the build rule below.
addon_bundled_names = thesubtitledb tvmaze episodes
addon_bundled_stamps =
all-local: $(VLC_QT_CHECK_DEP) $(QML_MODULE_STAMPS) $(addon_bundled_stamps)

if ENABLE_QT
BUILT_SOURCES += subtitle_consumer_key.hpp addon_distribution_paths.hpp
endif
CLEANFILES += subtitle_consumer_key.hpp addon_distribution_paths.hpp
.PHONY: subtitle-consumer-key-force
subtitle_consumer_key.hpp: subtitle-consumer-key-force $(srcdir)/scripts/subtitle-consumer-key.py
	$(AM_V_GEN)$(PYTHON3) $(srcdir)/scripts/subtitle-consumer-key.py --output $@

addon_distribution_paths.hpp: $(srcdir)/scripts/addon-distribution-paths.py
	$(AM_V_GEN)$(PYTHON3) $(srcdir)/scripts/addon-distribution-paths.py \
		--root "$(abs_builddir)/bundled-addons" --output $@

if !HAVE_QT_ZSTD
RCC_EXTRA_PARAMS += --no-zstd
endif

vlc_qt_check_SOURCES = vlc-qt-check.cpp plugins.hpp
vlc_qt_check_CXXFLAGS = $(AM_CXXFLAGS) $(QT_CFLAGS) -fPIC $(CXXFLAGS_qt)
vlc_qt_check_CPPFLAGS = $(AM_CPPFLAGS) $(CPPFLAGS_qt)
vlc_qt_check_LDADD = $(vlc_qt_libs)
vlc_qt_check_LDFLAGS = $(AM_LDFLAGS) $(QT_LDFLAGS)

libqt_plugin_la_CPPFLAGS = $(AM_CPPFLAGS) $(CPPFLAGS_qt) \
	-DQT_STRICT_ITERATORS \
	-DQT_USE_QSTRINGBUILDER \
	-DQT_NO_CAST_TO_ASCII \
	-DQT_NO_CAST_FROM_BYTEARRAY \
	-I$(srcdir) -I$(builddir) \
	-I$(builddir)/dialogs/extended \
	-I$(builddir)/dialogs/fingerprint \
	-I$(builddir)/dialogs/firstrun \
	-I$(builddir)/dialogs/help \
	-I$(builddir)/dialogs/messages \
	-I$(builddir)/dialogs/open \
	-I$(builddir)/dialogs/podcast \
	-I$(builddir)/dialogs/preferences \
	-I$(builddir)/dialogs/sout \
	-I$(builddir)/dialogs/vlm

libqt_plugin_la_CXXFLAGS = $(AM_CXXFLAGS) $(QT_CFLAGS) $(CXXFLAGS_qt) -fPIC
libqt_plugin_la_LIBADD = $(vlc_qt_libs) $(ADDON_PLATFORM_LIBS) libqt_addon_host.la
EXTRA_DIST += player/waveform_peaks.rs
if HAVE_LINUX
if HAVE_RUST
RUSTC ?= rustc
libwaveform_peaks.a: $(srcdir)/player/waveform_peaks.rs
	$(AM_V_GEN)$(RUSTC) --edition=2021 --crate-type=staticlib --target $(RUST_TARGET) -C panic=abort -C opt-level=3 -C relocation-model=pic -o $@ $<
CLEANFILES += libwaveform_peaks.a
libqt_plugin_la_CPPFLAGS += -DVLCCRAFT_RUST_WAVEFORM
libqt_plugin_la_LIBADD += libwaveform_peaks.a
endif
endif
if HAVE_LIBATOMIC
libqt_plugin_la_CXXFLAGS += -DQT_HAS_LIBATOMIC
libqt_plugin_la_LIBADD += -latomic
endif
libqt_plugin_la_LDFLAGS = $(AM_LDFLAGS) $(QT_LDFLAGS) $(GC_SECTIONS_LDFLAGS) $(ADDON_PLATFORM_LDFLAGS) $(QT_LOW_MEMORY_LDFLAGS)
if HAVE_OSX
libqt_plugin_la_LDFLAGS += -Wl,-framework,Cocoa
endif

if HAVE_X
if HAVE_XCB
libqt_plugin_la_CXXFLAGS += $(XCB_CFLAGS) -DQT_HAS_X11
libqt_plugin_la_LIBADD += $(XCB_LIBS) $(X_LIBS) $(X_PRE_LIB) -lX11
vlc_qt_check_CXXFLAGS += $(XCB_CFLAGS) -DQT_HAS_X11
endif
endif

if HAVE_WIN32
libqt_plugin_la_CXXFLAGS += $(LIBCOMCXXFLAGS)
libqt_plugin_la_LIBADD += $(LIBCOM) -lcomctl32 -luuid -ldwmapi
endif
if QT_UPDATE_CHECK
libqt_plugin_la_CPPFLAGS += -DUPDATE_CHECK
endif
if QT_QML_DEBUG
libqt_plugin_la_CPPFLAGS += -DQT_QML_DEBUG
endif
if HAVE_QT_GTK
libqt_plugin_la_CPPFLAGS += -DQT_HAS_GTK
endif

QT_ADDON_HOST_SOURCES = \
	addons/addon_manifest.cpp \
	addons/addon_manifest.hpp \
	addons/addon_metadata_attempt.cpp \
	addons/addon_metadata_attempt.hpp \
	addons/addon_prepared_metadata_invocation.cpp \
	addons/addon_prepared_metadata_invocation.hpp \
	addons/addon_prepared_artwork_asset.hpp \
	addons/addon_metadata_registry_epoch.cpp \
	addons/addon_metadata_registry_epoch.hpp \
	addons/addon_artwork_attempt_plan.cpp \
	addons/addon_artwork_attempt_plan.hpp \
	addons/addon_package_configuration.hpp \
	addons/addon_metadata_completion_policy.cpp \
	addons/addon_metadata_completion_policy.hpp \
	addons/addon_metadata_identity.hpp \
	addons/addon_package_store.cpp \
	addons/addon_package_store.hpp \
	addons/addon_store_authority.cpp \
	addons/addon_store_authority.hpp \
	addons/addon_store_process_fence.cpp \
	addons/addon_store_process_fence.hpp \
	addons/addon_store_profile_generation.cpp \
	addons/addon_store_profile_generation.hpp \
	addons/addon_store_profile_protocol.cpp \
	addons/addon_store_profile_protocol.hpp \
	addons/addon_store_profile_socket.cpp \
	addons/addon_store_profile_socket.hpp \
	addons/addon_store_profile_coordinator.cpp \
	addons/addon_store_profile_coordinator.hpp \
	addons/addon_store_profile_control.cpp \
	addons/addon_store_profile_control.hpp \
	addons/addon_store_profile_client.cpp \
	addons/addon_store_profile_client.hpp \
	addons/addon_store_profile_session.cpp \
	addons/addon_store_profile_session.hpp \
	addons/addon_profile_host.cpp \
	addons/addon_profile_host.hpp \
	addons/addon_process_launch.cpp \
	addons/addon_process_launch.hpp \
	addons/addon_precompiled_modules.cpp \
	addons/addon_candidate_check.cpp \
	addons/addon_candidate_check.hpp \
	addons/addon_precompiled_modules.hpp \
	addons/addon_native_wake.cpp \
	addons/addon_native_wake.hpp \
	addons/addon_native_notifications.cpp \
	addons/addon_native_notifications.hpp \
	addons/addon_catalogue_store_lock.hpp \
	addons/addon_credentials.cpp \
	addons/addon_credentials.hpp \
	addons/addon_device_authorization.cpp \
	addons/addon_manager_accounts.cpp \
	addons/addon_guest_projections.cpp \
	addons/addon_guest_projections.hpp \
	addons/addon_media_siblings.cpp \
	addons/addon_media_siblings.hpp \
	addons/addon_panel_icon.cpp \
	addons/addon_panel_icon.hpp \
	addons/addon_account_setup.cpp \
	addons/addon_account_setup.hpp \
	addons/addon_device_authorization.hpp \
	addons/addon_manager.cpp \
	addons/addon_manager.hpp \
	addons/addon_package_reader.hpp \
	addons/addon_metadata_catalogue_source.hpp \
	addons/addon_package_summaries.cpp \
	addons/addon_package_summaries.hpp \
	addons/addon_accepted_identities.cpp \
	addons/addon_accepted_identities.hpp \
	addons/addon_identity_choice.cpp \
	addons/addon_identity_choice.hpp \
	addons/addon_catalogue_view.cpp \
	addons/addon_catalogue_view.hpp \
	addons/addon_catalogue_view_manager.cpp \
	addons/addon_display_catalogue_reader.hpp \
	addons/addon_distribution_bootstrap.cpp \
	addons/addon_distribution_bootstrap.hpp \
	addons/addon_native_authority.hpp \
	addons/addon_network.cpp \
	addons/addon_network.hpp \
	addons/addon_public_network_policy.cpp \
	addons/addon_public_network_policy.hpp \
	addons/addon_worker.cpp \
	addons/addon_worker.hpp \
	addons/addon_metadata_coordinator.cpp \
	addons/addon_metadata_coordinator.hpp \
	addons/addon_result_retention.hpp \
	addons/addon_metadata_family_plan.cpp \
	addons/addon_metadata_family_plan.hpp \
	addons/addon_metadata_choices.cpp \
	addons/addon_metadata_choices.hpp \
	addons/addon_native_provider_context.cpp \
	addons/addon_native_provider_context.hpp \
	addons/addon_core_metadata_admission.cpp \
	addons/addon_core_metadata_admission.hpp \
	addons/addon_artwork_attempt_keeper.cpp \
	addons/addon_artwork_attempt_keeper.hpp \
	addons/addon_artwork_attempt_aggregate.cpp \
	addons/addon_artwork_attempt_aggregate.hpp \
	addons/addon_artwork_lookup_runner.cpp \
	addons/addon_artwork_lookup_runner.hpp \
	addons/addon_native_provider_artwork_assets.cpp \
	addons/addon_native_provider_artwork_assets.hpp \
	addons/addon_native_metadata_owner.cpp \
	addons/addon_native_metadata_owner.hpp \
	addons/addon_ui_registry.cpp \
	addons/addon_ui_registry.hpp \
	addons/addon_ui_assets.cpp \
	addons/addon_ui_assets.hpp \
	addons/addon_metadata_service.cpp \
	addons/addon_metadata_service.hpp \
	addons/addon_discovery_coordinator.cpp \
	addons/addon_discovery_coordinator.hpp \
	addons/addon_queue_transactions.cpp \
	addons/addon_queue_transactions.hpp \
	addons/addon_discovery_service.cpp \
	addons/addon_discovery_service.hpp \
	addons/addon_player_discovery.cpp \
	addons/addon_player_discovery.hpp \
	addons/addon_source_admissions.cpp \
	addons/addon_source_admissions.hpp \
	addons/addon_stream_manifest.cpp \
	addons/addon_stream_manifest.hpp \
	addons/addon_stream_http.cpp \
	addons/addon_stream_http.hpp \
	addons/addon_stream_policy.cpp \
	addons/addon_stream_policy.hpp \
	addons/addon_stream_sockets.cpp \
	addons/addon_stream_sockets.hpp \
	addons/addon_stream_lifetime.cpp \
	addons/addon_stream_lifetime.hpp \
	addons/addon_stream_shutdown.cpp \
	addons/addon_stream_shutdown.hpp \
	addons/addon_app_shutdown.cpp \
	addons/addon_app_shutdown.hpp \
	addons/addon_stream_dns.cpp \
	addons/addon_stream_dns.hpp \
	addons/addon_stream_proxy.cpp \
	addons/addon_stream_proxy.hpp \
	addons/addon_stream_proxy_native.cpp \
	addons/addon_stream_proxy_native.hpp \
	addons/addon_websocket_codec.cpp \
	addons/addon_websocket_codec.hpp \
	addons/addon_source_consent.cpp \
	addons/addon_source_consent.hpp \
	addons/addon_visualizer_catalog.cpp \
	addons/addon_visualizer_catalog.hpp \
	addons/addon_visualizer_resources.cpp \
	addons/addon_visualizer_resources.hpp \
	addons/addon_visualizer_worker.cpp \
	addons/addon_visualizer_worker.hpp \
	addons/addon_visualizer_render_queue.cpp \
	addons/addon_visualizer_render_queue.hpp \
	addons/addon_native_source_resolver.cpp \
	addons/addon_native_source_resolver.hpp \
	addons/addon_discovery_source_owner.cpp \
	addons/addon_discovery_source_owner.hpp \
	addons/addon_native_player_analysis.cpp \
	addons/addon_native_player_analysis.hpp \
	addons/addon_visualizer_worker_runtime.cpp \
	addons/addon_visualizer_activation.hpp \
	addons/addon_visualizer_clock.hpp \
	addons/addon_native_queue_store.cpp \
	addons/addon_native_queue_store.hpp \
	addons/addon_native_library_store.cpp \
	addons/addon_native_library_store.hpp \
	addons/addon_native_library_targets.cpp \
	addons/addon_native_library_targets.hpp \
	addons/addon_theme_service.cpp \
	addons/addon_theme_service.hpp \
	addons/addon_theme_document.cpp \
	addons/addon_theme_document.hpp \
	addons/addon_sessions.cpp \
	addons/addon_sessions.hpp \
	addons/addon_session_player.hpp \
	addons/addon_session_websocket.cpp \
	addons/addon_session_websocket.hpp \
	addons/addon_session_host.cpp \
	addons/addon_session_host.hpp \
	addons/addon_session_controller.cpp \
	addons/addon_session_controller.hpp \
	addons/addon_session_ui.cpp \
	addons/addon_session_ui.hpp \
	addons/addon_session_ui_manager.cpp \
	addons/addon_native_session_player.cpp \
	addons/addon_native_session_player.hpp \
	addons/addon_player_sessions.cpp \
	addons/addon_player_sessions.hpp \
	addons/addon_audio_analysis.cpp \
	addons/addon_audio_analysis.hpp \
	addons/addon_visual_scene.cpp \
	addons/addon_visual_scene.hpp \
	addons/addon_visualizer_parameters.cpp \
	addons/addon_visualizer_parameters.hpp \
	addons/addon_visualizers.cpp \
	addons/addon_visualizers.hpp \
	addons/addon_settings_migrations.cpp \
	addons/addon_settings_migrations.hpp \
	addons/addon_storage.cpp \
	addons/addon_storage.hpp \
	addons/addon_storage_data.cpp \
	addons/addon_storage_data.hpp \
	addons/addon_host_services.cpp \
	addons/addon_host_services.hpp \
	addons/addon_repository_updates.cpp \
	addons/addon_repository_updates.hpp \
	addons/addon_registry_types.cpp \
	addons/addon_registry_types.hpp \
	addons/addon_registry_client.cpp \
	addons/addon_registry_client.hpp \
	addons/addon_registry_install.cpp \
	addons/addon_registry_install.hpp \
	addons/addon_registry.cpp \
	addons/addon_registry.hpp \
	addons/addon_repository_jobs.cpp \
	addons/addon_repository_jobs.hpp \
	addons/addon_repository_cancellation.hpp \
	addons/addon_playable_gate.cpp \
	addons/addon_playable_gate.hpp \
	addons/addon_artwork_assets.cpp \
	addons/addon_artwork_assets.hpp \
	addons/addon_artwork_image.cpp \
	addons/addon_artwork_image.hpp \
	addons/addon_native_image_formats.hpp \
	addons/addon_native_artwork_assets.cpp \
	addons/addon_native_artwork_assets.hpp
QT_ADDON_HOST_MOC = \
	addons/addon_manager.moc.cpp \
	addons/addon_registry_client.moc.cpp \
	addons/addon_registry.moc.cpp \
	addons/addon_identity_choice.moc.cpp \
	addons/addon_package_summaries.moc.cpp \
	addons/addon_catalogue_view.moc.cpp \
	addons/addon_network.moc.cpp \
	addons/addon_worker.moc.cpp \
	addons/addon_metadata_coordinator.moc.cpp \
	addons/addon_device_authorization.moc.cpp \
	addons/addon_account_setup.moc.cpp \
	addons/addon_guest_projections.moc.cpp \
	addons/addon_media_siblings.moc.cpp \
	addons/addon_ui_registry.moc.cpp \
	addons/addon_ui_assets.moc.cpp \
	addons/addon_metadata_service.moc.cpp \
	addons/addon_discovery_coordinator.moc.cpp \
	addons/addon_queue_transactions.moc.cpp \
	addons/addon_discovery_service.moc.cpp \
	addons/addon_native_queue_store.moc.cpp \
	addons/addon_discovery_source_owner.moc.cpp \
	addons/addon_native_library_store.moc.cpp \
	addons/addon_native_library_targets.moc.cpp \
	addons/addon_theme_service.moc.cpp \
	addons/addon_sessions.moc.cpp \
	addons/addon_session_host.moc.cpp \
	addons/addon_session_ui.moc.cpp \
	addons/addon_native_metadata_owner.moc.cpp \
	addons/addon_player_sessions.moc.cpp \
	addons/addon_visualizers.moc.cpp \
	addons/addon_visualizer_catalog.moc.cpp \
	addons/addon_visualizer_resources.moc.cpp \
	addons/addon_visualizer_worker.moc.cpp \
	addons/addon_visualizer_render_queue.moc.cpp \
	addons/addon_host_services.moc.cpp \
	addons/addon_playable_gate.moc.cpp \
	addons/addon_artwork_assets.moc.cpp

libqt_addon_host_la_SOURCES = $(QT_ADDON_HOST_SOURCES)
nodist_libqt_addon_host_la_SOURCES = $(QT_ADDON_HOST_MOC)
if ENABLE_QT
BUILT_SOURCES += $(QT_ADDON_HOST_MOC)
CLEANFILES += $(QT_ADDON_HOST_MOC)
endif
libqt_addon_host_la_CPPFLAGS = $(libqt_plugin_la_CPPFLAGS)
libqt_addon_host_la_CXXFLAGS = $(libqt_plugin_la_CXXFLAGS)
libqt_addon_host_la_LDFLAGS = $(ADDON_PLATFORM_LDFLAGS)

ADDON_PLATFORM_LIBS =
ADDON_PLATFORM_LDFLAGS =
if HAVE_WIN32
ADDON_PLATFORM_LIBS += -ladvapi32 -lws2_32
endif
if HAVE_OSX
ADDON_PLATFORM_LDFLAGS += -framework Security
endif

EXTRA_DIST += addons/worker/Cargo.toml addons/worker/Cargo.lock addons/worker/src/main.rs
EXTRA_DIST += ../../access/bluray-episodes/Cargo.toml ../../access/bluray-episodes/Cargo.lock \
	../../access/bluray-episodes/src/main.rs \
	../../access/bluray-episodes/src/movie_db.rs \
	../../access/bluray-episodes/src/movie_index.tsv \
	../../access/bluray-episodes/src/movie_extras.tsv \
	../../access/bluray-episodes/src/TheDiscDb.LICENSE \
	../../access/bluray-episodes/src/generate_movie_index.py
EXTRA_DIST += ../../access/disc-match/Cargo.toml ../../access/disc-match/Cargo.lock \
	../../access/disc-match/src/main.rs
bin_SCRIPTS =
if BUILD_ADDON_RUNTIME
if !HAVE_DARWIN
if HAVE_WIN32
bin_SCRIPTS += vlccraft-bluray-episodes$(EXEEXT)
# Windows counterpart of the Linux edition matcher script.
bin_SCRIPTS += vlccraft-disc-match$(EXEEXT)
CLEANFILES += vlccraft-disc-match$(EXEEXT)
vlccraft-disc-match$(EXEEXT): $(srcdir)/../../access/disc-match/Cargo.toml $(srcdir)/../../access/disc-match/Cargo.lock $(srcdir)/../../access/disc-match/src/main.rs $(srcdir)/scripts/build-addon-worker.py
	$(AM_V_GEN)$(PYTHON3) $(srcdir)/scripts/build-addon-worker.py \
		--binary vlccraft-disc-match --cargo "$(ADDON_CARGO)" \
		--manifest "$(abs_srcdir)/../../access/disc-match/Cargo.toml" \
		--output "$@" --target "$(ADDON_RUST_TARGET)" --linker "$(ADDON_RUST_LINKER)" \
		--system "$(ADDON_RUNTIME_HOST_OS)" --cpu "$(ADDON_RUNTIME_HOST_CPU)" $(ADDON_RUNTIME_CROSS)
# The AirPlay 2 audio sender is the same separate program as on Linux.
bin_SCRIPTS += vlccraft-airplay2$(EXEEXT)
CLEANFILES += vlccraft-airplay2$(EXEEXT)
vlccraft-airplay2$(EXEEXT): $(top_srcdir)/extras/airplay2/Cargo.toml $(top_srcdir)/extras/airplay2/Cargo.lock $(top_srcdir)/extras/airplay2/src/main.rs $(srcdir)/scripts/build-addon-worker.py
	$(AM_V_GEN)$(PYTHON3) $(srcdir)/scripts/build-addon-worker.py \
		--binary vlccraft-airplay2 --cargo "$(ADDON_CARGO)" \
		--manifest "$(abs_top_srcdir)/extras/airplay2/Cargo.toml" \
		--output "$@" --target "$(ADDON_RUST_TARGET)" --linker "$(ADDON_RUST_LINKER)" \
		--system "$(ADDON_RUNTIME_HOST_OS)" --cpu "$(ADDON_RUNTIME_HOST_CPU)" $(ADDON_RUNTIME_CROSS)
else
pkglibexec_SCRIPTS = vlccraft-bluray-episodes$(EXEEXT)
endif
CLEANFILES += vlccraft-bluray-episodes$(EXEEXT)
vlccraft-bluray-episodes$(EXEEXT): $(srcdir)/../../access/bluray-episodes/Cargo.toml $(srcdir)/../../access/bluray-episodes/Cargo.lock $(srcdir)/../../access/bluray-episodes/src/main.rs $(srcdir)/../../access/bluray-episodes/src/movie_db.rs $(srcdir)/../../access/bluray-episodes/src/movie_index.tsv $(srcdir)/../../access/bluray-episodes/src/movie_extras.tsv $(srcdir)/../../access/bluray-episodes/src/TheDiscDb.LICENSE $(srcdir)/scripts/build-addon-worker.py
	$(AM_V_GEN)$(PYTHON3) $(srcdir)/scripts/build-addon-worker.py \
		--binary vlccraft-bluray-episodes --cargo "$(ADDON_CARGO)" \
		--manifest "$(abs_srcdir)/../../access/bluray-episodes/Cargo.toml" \
		--output "$@" --target "$(ADDON_RUST_TARGET)" --linker "$(ADDON_RUST_LINKER)" \
		--system "$(ADDON_RUNTIME_HOST_OS)" --cpu "$(ADDON_RUNTIME_HOST_CPU)" $(ADDON_RUNTIME_CROSS)
endif
bin_SCRIPTS += vlccraft-addon-worker$(EXEEXT)
CLEANFILES += vlccraft-addon-worker$(EXEEXT)
vlccraft-addon-worker$(EXEEXT): $(srcdir)/addons/worker/Cargo.toml $(srcdir)/addons/worker/Cargo.lock $(srcdir)/addons/worker/src/main.rs $(srcdir)/scripts/build-addon-worker.py
	$(AM_V_GEN)$(PYTHON3) $(srcdir)/scripts/build-addon-worker.py \
		--cargo "$(ADDON_CARGO)" --manifest "$(abs_srcdir)/addons/worker/Cargo.toml" \
		--output "$@" --target "$(ADDON_RUST_TARGET)" --linker "$(ADDON_RUST_LINKER)" \
		--system "$(ADDON_RUNTIME_HOST_OS)" --cpu "$(ADDON_RUNTIME_HOST_CPU)" $(ADDON_RUNTIME_CROSS)
libqt_plugin_la_CPPFLAGS += -DVLC_ADDON_WORKER_BUILD_PATH='"$(abs_builddir)/vlccraft-addon-worker$(EXEEXT)"'

# Build the bundled add-ons from source. Each package is staged in the build
# tree, where the app and the tests load it, and installed from there. Cargo
# decides what to rebuild, so the rule always runs.
addon_bundled_stamps += $(addprefix bundled-addons/,$(addsuffix .stamp,$(addon_bundled_names)))
.PHONY: bundled-addons-force
bundled-addons/%.stamp: bundled-addons-force $(srcdir)/scripts/build-bundled-addon.py
	$(AM_V_GEN)$(PYTHON3) $(srcdir)/scripts/build-bundled-addon.py build --cargo "$(ADDON_CARGO)" \
		--package "$(abs_top_srcdir)/contrib-addons/$*" --output "$(abs_builddir)/bundled-addons/$*" \
		--target-dir "$(abs_builddir)/bundled-addons-cargo" --stamp $@
install-data-local:
	$(PYTHON3) $(srcdir)/scripts/build-bundled-addon.py install --staged "$(abs_builddir)/bundled-addons" \
		--destination "$(DESTDIR)$(datadir)/vlc/addons/reference" $(addon_bundled_names)
uninstall-local:
	for name in $(addon_bundled_names); do rm -rf "$(DESTDIR)$(datadir)/vlc/addons/reference/$$name"; done
clean-local:
	rm -rf bundled-addons bundled-addons-cargo
endif

libqt_plugin_la_SOURCES = \
	addons/addon_visualizer_surface.cpp \
	addons/addon_visualizer_surface.hpp \
	addons/addon_player_visualizers.cpp \
	addons/addon_player_visualizers.hpp \
	qt.cpp qt.hpp plugins.hpp \
	dialogs/bookmarks/bookmarks.cpp dialogs/bookmarks/bookmarks.hpp \
	dialogs/dialogs/dialogmodel.cpp \
	dialogs/dialogs/dialogmodel.hpp \
	dialogs/dialogs_provider.cpp dialogs/dialogs_provider.hpp \
	dialogs/epg/EPGChannels.cpp \
	dialogs/epg/EPGChannels.hpp \
	dialogs/epg/EPGItem.cpp \
	dialogs/epg/EPGItem.hpp \
	dialogs/epg/EPGProgram.cpp \
	dialogs/epg/EPGProgram.hpp \
	dialogs/epg/EPGRuler.cpp dialogs/epg/EPGRuler.hpp \
	dialogs/epg/EPGView.cpp dialogs/epg/EPGView.hpp \
	dialogs/epg/EPGWidget.cpp \
	dialogs/epg/EPGWidget.hpp \
	dialogs/epg/epg.cpp dialogs/epg/epg.hpp \
	dialogs/extended/extended.cpp dialogs/extended/extended.hpp \
	dialogs/extended/extended_panels.cpp \
	dialogs/extended/extended_panels.hpp \
	dialogs/extensions/extensions.cpp dialogs/extensions/extensions.hpp \
	dialogs/extensions/extensions_manager.cpp dialogs/extensions/extensions_manager.hpp \
	dialogs/fingerprint/chromaprint.cpp \
	dialogs/fingerprint/chromaprint.hpp \
	dialogs/fingerprint/fingerprintdialog.cpp \
	dialogs/fingerprint/fingerprintdialog.hpp \
	dialogs/firstrun/firstrunwizard.cpp dialogs/firstrun/firstrunwizard.hpp \
	dialogs/gototime/gototime.cpp dialogs/gototime/gototime.hpp \
	dialogs/help/aboutmodel.hpp \
	dialogs/help/help.cpp dialogs/help/help.hpp \
	dialogs/mediainfo/info_panels.cpp dialogs/mediainfo/info_panels.hpp \
	dialogs/mediainfo/info_widgets.cpp dialogs/mediainfo/info_widgets.hpp \
	dialogs/mediainfo/mediainfo.cpp dialogs/mediainfo/mediainfo.hpp \
	dialogs/messages/messages.cpp dialogs/messages/messages.hpp \
	dialogs/open/open.cpp dialogs/open/open.hpp \
	dialogs/open/open_panels.cpp dialogs/open/open_panels.hpp \
	dialogs/open/openurl.cpp dialogs/open/openurl.hpp \
	dialogs/plugins/plugins.cpp dialogs/plugins/plugins.hpp \
	dialogs/podcast/podcast_configuration.cpp \
	dialogs/podcast/podcast_configuration.hpp \
	dialogs/preferences/complete_preferences.cpp \
	dialogs/preferences/complete_preferences.hpp \
	dialogs/preferences/expert_model.cpp \
	dialogs/preferences/expert_model.hpp \
	dialogs/preferences/expert_view.cpp \
	dialogs/preferences/expert_view.hpp \
	dialogs/preferences/redesign_preferences.cpp \
	dialogs/preferences/redesign_preferences.hpp \
	player/stereo_test_player.cpp \
	player/stereo_test_player.hpp \
	player/stereo_test_signal.hpp \
	dialogs/preferences/preferences.cpp \
	dialogs/preferences/preferences.hpp \
	dialogs/preferences/preferences_widgets.cpp \
	dialogs/preferences/preferences_widgets.hpp \
	dialogs/preferences/simple_preferences.cpp \
	dialogs/preferences/simple_preferences.hpp \
	dialogs/sout/convert.cpp dialogs/sout/convert.hpp \
	dialogs/sout/profile_selector.cpp \
	dialogs/sout/profile_selector.hpp \
	dialogs/sout/profiles.hpp \
	dialogs/sout/sout.cpp dialogs/sout/sout.hpp \
	dialogs/sout/sout_widgets.cpp \
	dialogs/sout/sout_widgets.hpp \
	dialogs/systray/systray.cpp \
	dialogs/systray/notification_policy.hpp \
	dialogs/systray/systray.hpp \
	dialogs/toolbar/controlbar_profile.hpp \
	dialogs/toolbar/controlbar_profile.cpp \
	dialogs/toolbar/controlbar_profile_model.cpp \
	dialogs/toolbar/controlbar_profile_model.hpp \
	dialogs/vlm/vlm.cpp dialogs/vlm/vlm.hpp \
	dialogs/playlists/playlists.cpp dialogs/playlists/playlists.hpp \
	maininterface/compositor.hpp \
	maininterface/compositor.cpp \
	maininterface/compositor_common.hpp \
	maininterface/compositor_common.cpp \
	maininterface/compositor_accessibility.cpp \
	maininterface/compositor_accessibility.hpp \
	maininterface/compositor_dummy.hpp \
	maininterface/compositor_dummy.cpp \
	maininterface/compositor_platform.hpp \
	maininterface/compositor_platform.cpp \
	maininterface/interface_window_handler.cpp \
	maininterface/interface_window_handler.hpp \
	maininterface/mainctx.cpp \
	maininterface/mainctx.hpp \
	maininterface/window_fullscreen.hpp \
	maininterface/window_csd_geometry.hpp \
	maininterface/mainctx_submodels.cpp maininterface/mainctx_submodels.hpp \
	maininterface/mainui.cpp \
	maininterface/addon_guest_sources.cpp \
	maininterface/addon_guest_sources.hpp \
	addons/addon_asset_image_provider.cpp \
	addons/addon_asset_image_provider.hpp \
	maininterface/mainui.hpp \
	maininterface/navigationmodel.cpp maininterface/navigationmodel.hpp \
	maininterface/videobackdrop.cpp maininterface/videobackdrop.hpp \
	maininterface/videosurface.cpp \
	maininterface/videosurface.hpp \
	maininterface/video_window_handler.cpp \
	maininterface/video_window_handler.hpp \
	maininterface/windoweffects_module.hpp \
	medialibrary/medialib.cpp \
	medialibrary/medialib.hpp \
	medialibrary/mlmediastore.cpp \
	medialibrary/mlmediastore.hpp \
	medialibrary/mlfileartwork.cpp medialibrary/mlfileartwork.hpp \
	medialibrary/mlalbum.cpp \
	medialibrary/mlalbum.hpp \
	medialibrary/mlalbummodel.cpp \
	medialibrary/mlalbummodel.hpp \
	medialibrary/mlaudio.cpp \
	medialibrary/mlaudio.hpp \
	medialibrary/mlaudiomodel.cpp \
	medialibrary/mlaudiomodel.hpp \
	medialibrary/mlartist.cpp \
	medialibrary/mlartist.hpp \
	medialibrary/mlartistmodel.cpp \
	medialibrary/mlartistmodel.hpp \
	medialibrary/mlbasemodel.cpp \
	medialibrary/mlbasemodel.hpp \
	medialibrary/mlbookmarkmodel.cpp \
	medialibrary/mlbookmarkmodel.hpp \
	medialibrary/mlevent.hpp \
	medialibrary/mlfolder.cpp \
	medialibrary/mlfolder.hpp \
	medialibrary/mlfoldersmodel.cpp \
	medialibrary/mlfoldersmodel.hpp \
	medialibrary/mlgenre.cpp \
	medialibrary/mlgenre.hpp \
	medialibrary/mlgenremodel.cpp \
	medialibrary/mlgenremodel.hpp \
	medialibrary/mlgroup.cpp \
	medialibrary/mlgroup.hpp \
	medialibrary/mlhelper.cpp \
	medialibrary/mlhelper.hpp \
	medialibrary/mlthreadpool.cpp \
	medialibrary/mljoinedthreadrunner.cpp \
	medialibrary/mljoinedthreadrunner.hpp \
	medialibrary/mltaskid.hpp \
	medialibrary/mlthreadpool.hpp \
	medialibrary/mlqmltypes.hpp \
	medialibrary/mlmedia.hpp \
	medialibrary/mlqueryparams.cpp \
	medialibrary/mlqueryparams.hpp \
	medialibrary/mlrecentmediamodel.cpp \
	medialibrary/mlrecentmediamodel.hpp \
	medialibrary/mlrecentaudiomodel.cpp \
	medialibrary/mlrecentaudiomodel.hpp \
	medialibrary/mlplayedartistmodel.cpp \
	medialibrary/mlplayedartistmodel.hpp \
	medialibrary/mlrecentvideomodel.cpp \
	medialibrary/mlrecentvideomodel.hpp \
	medialibrary/mlurlmodel.cpp \
	medialibrary/mlurlmodel.hpp \
	medialibrary/mlvideo.cpp \
	medialibrary/mlvideo.hpp \
	medialibrary/mlvideofoldersmodel.cpp \
	medialibrary/mlvideofoldersmodel.hpp \
	medialibrary/mlvideogroupsmodel.cpp \
	medialibrary/mlvideogroupsmodel.hpp \
	medialibrary/mlmediamodel.cpp \
	medialibrary/mlmediamodel.hpp \
	medialibrary/mlvideomodel.cpp \
	medialibrary/mlvideomodel.hpp \
	medialibrary/mlplaylist.cpp \
	medialibrary/mlplaylist.hpp \
	medialibrary/mlplaylistlistmodel.cpp \
	medialibrary/mlplaylistlistmodel.hpp \
	medialibrary/mlplaylistmedia.cpp \
	medialibrary/mlplaylistmedia.hpp \
	medialibrary/mlplaylistmodel.cpp \
	medialibrary/mlplaylistmodel.hpp \
	medialibrary/thumbnailcollector.hpp \
	medialibrary/thumbnailcollector.cpp \
	medialibrary/mlcustomcover.hpp \
	medialibrary/mlcustomcover.cpp \
	menus/custom_menus.cpp \
	menus/custom_menus.hpp \
	menus/qml_menu_wrapper.cpp \
	menus/qml_menu_wrapper.hpp \
	menus/menus.cpp menus/menus.hpp \
	menus/redesign_menu_style.cpp menus/redesign_menu_style.hpp \
	network/addonsmodel.cpp \
	network/addonsmodel.hpp \
	network/mediatreelistener.cpp \
	network/mediatreelistener.hpp \
	network/devicesourceprovider.cpp \
	network/devicesourceprovider.hpp \
	network/networkbasemodel.cpp \
	network/networkbasemodel.hpp \
	network/networkdevicemodel.cpp \
	network/networkdevicemodel.hpp \
	network/networksourcesmodel.cpp \
	network/networkplaylistmodel.cpp network/networkplaylistmodel.hpp \
	network/networksourcesmodel.hpp \
	network/networkmediamodel.cpp \
	network/networkmediamodel.hpp \
	network/standardpathmodel.cpp \
	network/standardpathmodel.hpp \
	network/vlcmediasourcewrapper.hpp \
	style/qtthemeprovider.hpp \
	style/colorcontext.cpp \
	style/colorcontext.hpp \
	style/systempalette.cpp \
	style/systempalette.hpp \
	style/vlcicons.cpp 	style/vlcicons.hpp \
	style/defaultthemeproviders.hpp \
	style/systempalettethemeprovider.cpp \
	player/input_models.cpp player/input_models.hpp \
	player/delay_estimator.cpp \
	player/delay_estimator.hpp \
	player/player_controller.cpp player/player_controller.hpp player/player_controller_p.hpp player/music_analysis.hpp \
	player/series_model.cpp player/series_model.hpp \
	player/episode_metadata.cpp player/episode_metadata.hpp \
	util/seek_preview_cache.hpp util/seek_preview_image_provider.hpp \
	util/second_read.hpp \
	util/subtitle_source_service.hpp util/subtitle_source_service.cpp \
	util/thumbnail_cache.hpp util/thumbnail_cache.cpp \
	util/github_release_service.hpp util/github_release_service.cpp \
	util/release_info.hpp util/release_info.cpp \
	player/subtitle_timeline_scanner.cpp player/subtitle_timeline_scanner.hpp \
	player/audio_waveform_scanner.cpp player/audio_waveform_scanner.hpp \
	util/podcast_metadata.hpp \
	player/player_controlbar_model.cpp player/player_controlbar_model.hpp \
	player/control_list_model.cpp player/control_list_model.hpp \
	player/control_list_filter.cpp \
	player/control_list_filter.hpp \
	playlist/media.hpp \
	playlist/playlist_common.hpp \
	playlist/playlist_controller.cpp \
	playlist/playlist_controller.hpp \
	playlist/playlist_controller_p.hpp \
	playlist/playlist_item.cpp \
	playlist/playlist_item.hpp \
	playlist/playlist_model.cpp \
	playlist/playlist_model.hpp \
	playlist/playlist_tree_model.cpp \
	playlist/playlist_tree_model.hpp \
	playlist/playlist_model_p.hpp \
	util/asynctask.hpp \
	util/accessible_compat_attached.cpp util/accessible_compat_attached.hpp \
	util/audio_device_model.cpp  \
	util/audio_device_model.hpp util/audio_output_profile.hpp util/onkyo_status.hpp util/cec_status.hpp \
	util/keydb_update.hpp \
	util/redesign_folder_model.cpp util/redesign_folder_model.hpp \
	util/series_discovery.hpp \
	util/workerthreadset.hpp util/workerthreadset.cpp \
	util/base_model.hpp util/base_model_p.hpp util/base_model.cpp \
	util/color_scheme_model.cpp util/color_scheme_model.hpp \
	util/redesign_widget_theme.cpp util/redesign_widget_theme.hpp \
	util/scroll_focus_tracker.cpp util/scroll_focus_tracker.hpp \
	util/playlist_cover_store.hpp \
	util/artwork_selection.cpp util/artwork_selection.hpp \
	util/filter_chain_edit.hpp util/track_matching.hpp util/media_identity.hpp util/media_fingerprint.hpp util/media_identity_vlc.hpp util/episode_title_cache.hpp util/media_identity_ml.hpp util/artwork_discovery.hpp util/artwork_store.hpp util/subtitle_matching.hpp \
	util/local_file_url.hpp \
	util/gettext_translator.cpp util/gettext_translator.hpp \
	util/interface_translator.cpp util/interface_translator.hpp \
	util/ui_notifier.cpp util/ui_notifier.hpp \
	util/color_svg_image_provider.cpp util/color_svg_image_provider.hpp \
	util/vlcaccess_image_provider.cpp util/vlcaccess_image_provider.hpp \
	util/covergenerator.cpp \
	util/covergenerator.hpp \
	util/imageluminanceextractor.cpp util/imageluminanceextractor.hpp \
	util/csdbuttonmodel.cpp util/csdbuttonmodel.hpp \
	util/csdmenu.cpp util/csdmenu.hpp \
	util/imagehelper.cpp util/imagehelper.hpp \
	util/keyhelper.cpp util/keyhelper.hpp \
	util/listcache.hxx util/listcache.hpp \
	util/listcacheloader.hpp \
	util/locallistcacheloader.hpp \
	util/locallistbasemodel.hpp \
	util/navigation_history.cpp util/navigation_history.hpp \
	util/item_key_event_filter.cpp \
	util/item_key_event_filter.hpp \
	util/flickable_scroll_handler.cpp \
	util/flickable_scroll_handler.hpp \
	util/qt_dirs.cpp util/qt_dirs.hpp \
	util/proxycolumnmodel.hpp \
	util/registry.cpp util/registry.hpp \
	util/renderer_manager.cpp util/renderer_manager.hpp \
	util/singleton.hpp \
	util/soutchain.cpp util/soutchain.hpp \
	util/validators.cpp util/validators.hpp \
	util/varcommon_p.hpp \
	util/varchoicemodel.cpp  util/varchoicemodel.hpp \
	util/variables.cpp util/variables.hpp \
	util/vlchotkeyconverter.cpp util/vlchotkeyconverter.hpp \
	util/postprocessing_preferences.hpp \
	util/file_log_preferences.hpp \
	util/preference_values.hpp \
	util/message_log.hpp \
	util/message_log_buffer.hpp \
	util/video_window_geometry.hpp \
	util/vlctick.cpp \
	util/vlctick.hpp \
	util/shared_input_item.hpp \
	util/fast_gaussian_blur_template.h \
	util/effects_image_provider.cpp \
	util/effects_image_provider.hpp \
	util/qsgtextureview.cpp \
	util/qsgtextureview.hpp \
	util/dismiss_popup_event_filter.cpp \
	util/dismiss_popup_event_filter.hpp \
	util/list_selection_model.cpp \
	util/list_selection_model.hpp \
	util/model_recovery_agent.hpp \
	util/vlcqtmessagehandler.cpp \
	util/vlcqtmessagehandler.hpp \
	util/hang_reporter.cpp \
	util/background_watcher.cpp \
	util/background_watcher.hpp \
	util/hang_reporter.hpp \
	util/colorizedsvgicon.cpp \
	util/colorizedsvgicon.hpp \
	util/textureproviderobserver.cpp \
	util/textureproviderobserver.hpp \
	util/kirigamiwheelhandler.cpp \
	util/kirigamiwheelhandler.hpp \
	util/textureproviderindirection.cpp \
	util/textureproviderindirection.hpp \
	util/sgmanipulator.cpp \
	util/sgmanipulator.hpp \
	util/pointingtooltipattached.hpp \
	util/video_backdrop_region.hpp \
	util/video_backdrop_reporter.hpp \
	widgets/native/animators.cpp \
	widgets/native/animators.hpp \
	widgets/native/customwidgets.cpp widgets/native/customwidgets.hpp \
	widgets/native/embedded_file_browser.cpp widgets/native/embedded_file_browser.hpp \
	widgets/native/csdthemeimage.cpp \
	widgets/native/csdthemeimage.hpp \
	widgets/native/interface_widgets.cpp \
	widgets/native/interface_widgets.hpp \
	widgets/native/navigation_attached.cpp \
	widgets/native/navigation_attached.hpp \
	widgets/native/mlfolderseditor.cpp \
	widgets/native/mlfolderseditor.hpp \
	widgets/native/qvlcframe.cpp \
	widgets/native/qvlcframe.hpp \
	widgets/native/searchlineedit.cpp widgets/native/searchlineedit.hpp \
	widgets/native/viewblockingrectangle.cpp widgets/native/viewblockingrectangle.hpp \
	widgets/native/softwarebackdropblur.cpp widgets/native/softwarebackdropblur.hpp \
	widgets/native/backdropblenditem.cpp widgets/native/backdropblenditem.hpp \
	widgets/native/roundedcornermask.cpp widgets/native/roundedcornermask.hpp \
	widgets/native/fadingedgemask.cpp widgets/native/fadingedgemask.hpp

# Meta-object compilation

moc_verbose = $(moc_verbose_$(V))
moc_verbose_ = $(moc_verbose__$(AM_DEFAULT_VERBOSITY))
moc_verbose_0 = @echo "  MOC     " $@;
moc_verbose__0 = $(moc_verbose_0)

MOC_EXTRA_ARGS =
if HAVE_QMLTYPEREGISTRAR
if HAVE_QMLCACHEGEN
MOC_EXTRA_ARGS += --output-json
endif
endif

.hpp.moc.cpp:
	$(moc_verbose)$(MOC) $(MOC_CPPFLAGS) -o $@ $< $(MOC_EXTRA_ARGS)

.cpp.moc:
	$(moc_verbose)$(MOC) $(MOC_CPPFLAGS) -o $@ $< $(MOC_EXTRA_ARGS)

# These MOC files depend on the configure settings:
dialogs/dialogs_provider.moc.cpp dialogs/vlm/vlm.moc.cpp: $(top_builddir)/config.h

nodist_libqt_plugin_la_SOURCES = \
	addons/addon_visualizer_surface.moc.cpp \
	dialogs/bookmarks/bookmarks.moc.cpp \
	dialogs/dialogs/dialogmodel.moc.cpp \
	dialogs/dialogs_provider.moc.cpp \
	dialogs/epg/EPGChannels.moc.cpp \
	dialogs/epg/EPGProgram.moc.cpp \
	dialogs/epg/EPGRuler.moc.cpp \
	dialogs/epg/EPGView.moc.cpp \
	dialogs/epg/EPGWidget.moc.cpp \
	dialogs/epg/epg.moc.cpp \
	dialogs/extended/extended.moc.cpp \
	dialogs/extended/extended_panels.moc.cpp \
	dialogs/extensions/extensions.moc.cpp \
	dialogs/extensions/extensions_manager.moc.cpp \
	dialogs/fingerprint/chromaprint.moc.cpp \
	dialogs/fingerprint/fingerprintdialog.moc.cpp \
	dialogs/firstrun/firstrunwizard.moc.cpp \
	dialogs/gototime/gototime.moc.cpp \
	dialogs/help/aboutmodel.moc.cpp \
	dialogs/help/help.moc.cpp \
	dialogs/mediainfo/info_panels.moc.cpp \
	dialogs/mediainfo/info_widgets.moc.cpp \
	dialogs/mediainfo/mediainfo.moc.cpp \
	dialogs/messages/messages.moc.cpp \
	dialogs/open/open.moc.cpp \
	dialogs/open/open_panels.moc.cpp \
	dialogs/open/openurl.moc.cpp \
	dialogs/plugins/plugins.moc.cpp \
	dialogs/podcast/podcast_configuration.moc.cpp \
	dialogs/preferences/complete_preferences.moc.cpp \
	dialogs/preferences/expert_model.moc.cpp \
	dialogs/preferences/expert_view.moc.cpp \
	dialogs/preferences/redesign_preferences.moc.cpp \
	dialogs/preferences/preferences.moc.cpp \
	dialogs/preferences/preferences_widgets.moc.cpp \
	dialogs/preferences/simple_preferences.moc.cpp \
	dialogs/sout/convert.moc.cpp \
	dialogs/sout/profile_selector.moc.cpp \
	dialogs/sout/sout.moc.cpp \
	dialogs/sout/sout_widgets.moc.cpp \
	dialogs/systray/systray.moc.cpp \
	dialogs/toolbar/controlbar_profile.moc.cpp \
	dialogs/toolbar/controlbar_profile_model.moc.cpp \
	dialogs/playlists/playlists.moc.cpp \
	maininterface/compositor.moc.cpp \
	maininterface/compositor_common.moc.cpp \
	maininterface/compositor_dummy.moc.cpp \
	maininterface/compositor_platform.moc.cpp \
	maininterface/interface_window_handler.moc.cpp \
	maininterface/mainctx.moc.cpp \
	maininterface/mainctx_submodels.moc.cpp \
	maininterface/mainui.moc.cpp \
	maininterface/navigationmodel.moc.cpp \
	maininterface/videobackdrop.moc.cpp \
	maininterface/videosurface.moc.cpp \
	maininterface/video_window_handler.moc.cpp \
	medialibrary/medialib.moc.cpp \
	medialibrary/mlmediastore.moc.cpp \
	medialibrary/mlfileartwork.moc.cpp \
	medialibrary/mlalbummodel.moc.cpp \
	medialibrary/mlaudiomodel.moc.cpp \
	medialibrary/mlartistmodel.moc.cpp \
	medialibrary/mlbookmarkmodel.moc.cpp \
	medialibrary/mlbasemodel.moc.cpp \
	medialibrary/mlfoldersmodel.moc.cpp \
	medialibrary/mlgenremodel.moc.cpp \
	medialibrary/mlthreadpool.moc.cpp \
	medialibrary/mlqmltypes.moc.cpp \
	medialibrary/mlrecentmediamodel.moc.cpp \
	medialibrary/mlrecentaudiomodel.moc.cpp \
	medialibrary/mlplayedartistmodel.moc.cpp \
	medialibrary/mlrecentvideomodel.moc.cpp \
	medialibrary/mlurlmodel.moc.cpp \
	medialibrary/mlvideo.moc.cpp \
	medialibrary/mlmediamodel.moc.cpp \
	medialibrary/mlvideomodel.moc.cpp \
	medialibrary/mlplaylistlistmodel.moc.cpp \
	medialibrary/mlplaylistmodel.moc.cpp \
	medialibrary/mlvideofoldersmodel.moc.cpp \
	medialibrary/mlvideogroupsmodel.moc.cpp \
	medialibrary/thumbnailcollector.moc.cpp \
	menus/custom_menus.moc.cpp \
	menus/qml_menu_wrapper.moc.cpp \
	menus/menus.moc.cpp \
	network/addonsmodel.moc.cpp \
	network/devicesourceprovider.moc.cpp \
	network/networkdevicemodel.moc.cpp \
	network/networkbasemodel.moc.cpp \
	network/networksourcesmodel.moc.cpp \
	network/networkplaylistmodel.moc.cpp \
	network/networkmediamodel.moc.cpp \
	network/standardpathmodel.moc.cpp \
	style/colorcontext.moc.cpp \
	style/systempalette.moc.cpp \
	style/vlcicons.moc.cpp \
	player/delay_estimator.moc.cpp \
	player/input_models.moc.cpp \
	util/subtitle_source_service.moc.cpp \
	util/thumbnail_cache.moc.cpp \
	util/github_release_service.moc.cpp \
	player/player_controller.moc.cpp \
	player/series_model.moc.cpp \
	player/episode_metadata.moc.cpp \
	player/player_controlbar_model.moc.cpp \
	player/control_list_model.moc.cpp \
	player/control_list_filter.moc.cpp \
	playlist/playlist_controller.moc.cpp \
	playlist/playlist_item.moc.cpp \
	playlist/playlist_model.moc.cpp \
	playlist/playlist_tree_model.moc.cpp \
	util/asynctask.moc.cpp \
	util/accessible_compat_attached.moc.cpp \
	util/audio_device_model.moc.cpp \
	util/redesign_folder_model.moc.cpp \
	util/workerthreadset.moc.cpp \
	util/base_model.moc.cpp \
	util/color_scheme_model.moc.cpp \
	util/ui_notifier.moc.cpp \
	util/color_svg_image_provider.moc.cpp \
	util/vlcaccess_image_provider.moc.cpp \
	util/imageluminanceextractor.moc.cpp \
	util/csdbuttonmodel.moc.cpp \
	util/csdmenu.moc.cpp \
	util/keyhelper.moc.cpp \
	util/listcache.moc.cpp \
	util/locallistcacheloader.moc.cpp \
	util/navigation_history.moc.cpp \
	util/item_key_event_filter.moc.cpp \
	util/effects_image_provider.moc.cpp \
	util/flickable_scroll_handler.moc.cpp \
	util/renderer_manager.moc.cpp \
	util/validators.moc.cpp \
	util/varchoicemodel.moc.cpp \
	util/variables.moc.cpp \
	util/vlctick.moc.cpp \
	util/dismiss_popup_event_filter.moc.cpp \
	util/list_selection_model.moc.cpp \
	util/vlchotkeyconverter.moc.cpp \
	util/qsgtextureview.moc.cpp \
	util/textureproviderobserver.moc.cpp \
	util/kirigamiwheelhandler.moc.cpp \
	util/textureproviderindirection.moc.cpp \
	util/sgmanipulator.moc.cpp \
	util/pointingtooltipattached.moc.cpp \
	widgets/native/animators.moc.cpp \
	widgets/native/csdthemeimage.moc.cpp \
	widgets/native/customwidgets.moc.cpp \
	widgets/native/embedded_file_browser.moc.cpp \
	util/interface_translator.moc.cpp \
	widgets/native/interface_widgets.moc.cpp \
	widgets/native/navigation_attached.moc.cpp \
	widgets/native/mlfolderseditor.moc.cpp \
	widgets/native/searchlineedit.moc.cpp \
	widgets/native/viewblockingrectangle.moc.cpp \
	widgets/native/softwarebackdropblur.moc.cpp \
	widgets/native/backdropblenditem.moc.cpp \
	widgets/native/roundedcornermask.moc.cpp \
	widgets/native/fadingedgemask.moc.cpp

if HAVE_QMLTYPEREGISTRAR
if HAVE_QMLCACHEGEN
CLEANFILES += $(nodist_libqt_plugin_la_SOURCES:.moc.cpp=.moc.cpp.json)
endif
endif

nodist_libqt_plugin_la_SOURCES += \
	dialogs/extended/ui_video_effects.h \
	dialogs/fingerprint/ui_fingerprintdialog.h \
	dialogs/help/ui_about.h \
	dialogs/help/ui_update.h \
	dialogs/messages/ui_messages_panel.h \
	dialogs/open/ui_open.h \
	dialogs/open/ui_open_capture.h \
	dialogs/open/ui_open_disk.h \
	dialogs/open/ui_open_file.h \
	dialogs/open/ui_open_net.h \
	dialogs/podcast/ui_podcast_configuration.h \
	dialogs/preferences/ui_sprefs_audio.h \
	dialogs/preferences/ui_sprefs_input.h \
	dialogs/preferences/ui_sprefs_interface.h \
	dialogs/preferences/ui_sprefs_medialibrary.h \
	dialogs/preferences/ui_sprefs_subtitles.h \
	dialogs/preferences/ui_sprefs_video.h \
	dialogs/sout/ui_profiles.h \
	dialogs/sout/ui_sout.h \
	dialogs/vlm/ui_vlm.h


# windows compositor

if HAVE_WIN32

libqt_plugin_la_SOURCES += \
	maininterface/mainctx_win32.cpp \
	maininterface/mainctx_win32.hpp \
	maininterface/compositor_win7.cpp \
	maininterface/compositor_win7.hpp \
	style/windowsthemeprovider.cpp \
	maininterface/win32windoweffects_module.cpp \
	maininterface/win32windoweffects_module.hpp \
	util/csdmenu_win32.c \
	util/csdmenu_win32.h \
	util/win32_emutls.cpp

nodist_libqt_plugin_la_SOURCES += maininterface/mainctx_win32.moc.cpp \
	maininterface/compositor_win7.moc.cpp

libqt_plugin_la_SOURCES += \
	maininterface/compositor_dcomp.cpp \
	maininterface/compositor_dcomp.hpp \
	maininterface/compositor_dcomp_background.hpp \
	maininterface/compositor_dcomp_backdrop.cpp maininterface/compositor_dcomp_backdrop.hpp \
	maininterface/compositor_dcomp_error.hpp \
	maininterface/compositor_dcomp_acrylicsurface.hpp \
	maininterface/compositor_dcomp_acrylicsurface.cpp

nodist_libqt_plugin_la_SOURCES += \
	maininterface/compositor_dcomp_acrylicsurface.moc.cpp \
	maininterface/compositor_dcomp.moc.cpp

endif

# X11 compositor

if HAVE_X
if HAVE_QT_XCB
if HAVE_XCB
if HAVE_XCB_DAMAGE
if HAVE_XCB_XFIXES

libqt_plugin_la_CXXFLAGS += -DQT_HAS_X11_COMPOSITOR \
	$(QT_X11_CFLAGS) $(XCB_RENDER_CFLAGS) $(XCB_COMPOSITE_CFLAGS) $(XCB_DAMAGE_CFLAGS) $(XCB_XFIXES_CFLAGS)

libqt_plugin_la_LIBADD += $(QT_X11_LIBS) $(XCB_RENDER_LIBS) $(XCB_COMPOSITE_LIBS) $(XCB_DAMAGE_LIBS) $(XCB_XFIXES_LIBS)

libqt_plugin_la_SOURCES += \
	maininterface/compositor_x11.cpp \
	maininterface/compositor_x11.hpp \
	maininterface/compositor_x11_backdrop.cpp \
	maininterface/compositor_x11_backdrop.hpp \
	maininterface/compositor_x11_renderclient.cpp \
	maininterface/compositor_x11_renderclient.hpp \
	maininterface/compositor_x11_renderwindow.cpp \
	maininterface/compositor_x11_renderwindow.hpp \
	maininterface/compositor_x11_uisurface.cpp \
	maininterface/compositor_x11_uisurface.hpp \
	maininterface/compositor_x11_utils.cpp \
	maininterface/compositor_x11_utils.hpp

nodist_libqt_plugin_la_SOURCES += \
	maininterface/compositor_x11.moc.cpp \
	maininterface/compositor_x11_renderclient.moc.cpp \
	maininterface/compositor_x11_renderwindow.moc.cpp \
	maininterface/compositor_x11_uisurface.moc.cpp

#extra X11 features

libqt_x11_plugin_la_CXXFLAGS = $(AM_CXXFLAGS) $(XCB_CFLAGS) $(XCB_RENDER_CFLAGS) $(XCB_COMPOSITE_CFLAGS) $(XCB_DAMAGE_CFLAGS) $(XCB_XFIXES_CFLAGS)
libqt_x11_plugin_la_LIBADD = $(XCB_LIBS) $(XCB_RENDER_LIBS) $(XCB_COMPOSITE_LIBS) $(XCB_DAMAGE_LIBS) $(XCB_XFIXES_LIBS)
libqt_x11_plugin_la_SOURCES = \
	maininterface/qt_x11_plugin.c \
	maininterface/compositor_x11_utils.hpp \
	maininterface/compositor_x11_utils.cpp \
	util/csdmenu_module.h \
	util/csdmenu_x11.cpp \
	util/csdmenu_x11.h

if ENABLE_QT
gui_PLUGINS += libqt_x11_plugin.la
endif

endif
endif
endif
endif
endif

# wayland compositor

if HAVE_WAYLAND
if HAVE_QT_GUI_PRIVATE

libqt_plugin_la_CPPFLAGS += -DQT_HAS_WAYLAND_COMPOSITOR

libqt_plugin_la_SOURCES += \
	maininterface/compositor_wayland.cpp \
	maininterface/compositor_wayland.hpp


nodist_libqt_plugin_la_SOURCES += \
	maininterface/compositor_wayland.moc.cpp

libqt_wayland_plugin_la_CFLAGS = $(AM_CFLAGS) $(WAYLAND_CLIENT_CFLAGS)
libqt_wayland_plugin_la_LIBADD =  $(WAYLAND_CLIENT_LIBS) $(LIBM)
libqt_wayland_plugin_la_SOURCES = \
	maininterface/qt_wayland_plugin.c \
	maininterface/compositor_wayland_module.c \
	maininterface/compositor_wayland_module.h

#if WAYLAND_PROTOCOLS
#if WAYLAND_SCANNER
libqt_wayland_plugin_la_CFLAGS += -DQT_HAS_WAYLAND_PROTOCOLS -I$(builddir)/maininterface

libqt_wayland_plugin_la_SOURCES += \
	util/csdmenu_wayland.c \
	util/csdmenu_wayland.h \
	util/csdmenu_module.h

nodist_libqt_wayland_plugin_la_SOURCES = \
	maininterface/xdg-shell-client-protocol.h \
	maininterface/xdg-shell-protocol.c

libqt_wayland_plugin_la_CFLAGS += -DQT_HAS_WAYLAND_FRACTIONAL_SCALING
nodist_libqt_wayland_plugin_la_SOURCES += \
	maininterface/viewporter-client-protocol.h \
	maininterface/viewporter-protocol.c

maininterface/viewporter-client-protocol.h: \
		$(WAYLAND_PROTOCOLS)/stable/viewporter/viewporter.xml
	$(AM_V_GEN)$(WAYLAND_SCANNER) client-header $< $@

maininterface/viewporter-protocol.c: \
		$(WAYLAND_PROTOCOLS)/stable/viewporter/viewporter.xml \
		maininterface/viewporter-client-protocol.h
	$(AM_V_GEN)$(WAYLAND_SCANNER) private-code $< $@

BUILT_SOURCES += $(nodist_libqt_wayland_plugin_la_SOURCES)

maininterface/xdg-shell-client-protocol.h: $(WAYLAND_PROTOCOLS)/stable/xdg-shell/xdg-shell.xml
	$(AM_V_GEN)$(WAYLAND_SCANNER) client-header $< $@

maininterface/xdg-shell-protocol.c: $(WAYLAND_PROTOCOLS)/stable/xdg-shell/xdg-shell.xml
	$(AM_V_GEN)$(WAYLAND_SCANNER) private-code $< $@

#endif
#endif

if ENABLE_QT
gui_PLUGINS += libqt_wayland_plugin.la
endif

endif
endif

if !HAVE_WIN32
if HAVE_KF6WINDOWSYSTEM

libqt_plugin_la_CPPFLAGS += -DQT_HAS_KWINDOWSYSTEM_PLUGIN

libqt_kwindowsystem_plugin_la_CXXFLAGS = $(AM_CXXFLAGS) $(KF6WINDOWSYSTEM_CFLAGS)
libqt_kwindowsystem_plugin_la_LIBADD =  $(KF6WINDOWSYSTEM_LIBS) $(QT_LIBS)
libqt_kwindowsystem_plugin_la_LDFLAGS = $(AM_LDFLAGS) $(QT_LDFLAGS)
libqt_kwindowsystem_plugin_la_SOURCES = \
	maininterface/kwindowsystem_module.cpp

if ENABLE_QT
gui_PLUGINS += libqt_kwindowsystem_plugin.la
endif
endif
endif

# User interface compilation

uic_verbose = $(uic_verbose_$(V))
uic_verbose_ = $(uic_verbose__$(AM_DEFAULT_VERBOSITY))
uic_verbose_0 = @echo "  UIC     " $@;
uic_verbose__0 = $(uic_verbose_0)

MOC_CPPFLAGS = $(DEFS) \
	-I$(top_srcdir)/include -I$(top_builddir)/include -I$(top_builddir) \
	$(QT_MOC_INCLUDE_DIRS) \
	$(QT_CFLAGS) \
	$(libqt_plugin_la_CPPFLAGS)
if HAVE_DARWIN
MOC_CPPFLAGS += -DQ_OS_MAC
endif
if HAVE_WIN32
MOC_CPPFLAGS += -D_WIN32
endif

libqt_plugin_la_UI = \
	dialogs/extended/video_effects.ui \
	dialogs/fingerprint/fingerprintdialog.ui \
	dialogs/help/about.ui \
	dialogs/help/update.ui \
	dialogs/messages/messages_panel.ui \
	dialogs/open/open.ui \
	dialogs/open/open_capture.ui \
	dialogs/open/open_disk.ui \
	dialogs/open/open_file.ui \
	dialogs/open/open_net.ui \
	dialogs/podcast/podcast_configuration.ui \
	dialogs/preferences/sprefs_audio.ui \
	dialogs/preferences/sprefs_input.ui \
	dialogs/preferences/sprefs_interface.ui \
	dialogs/preferences/sprefs_medialibrary.ui \
	dialogs/preferences/sprefs_subtitles.ui \
	dialogs/preferences/sprefs_video.ui \
	dialogs/sout/profiles.ui \
	dialogs/sout/sout.ui \
	dialogs/vlm/vlm.ui
EXTRA_DIST += $(libqt_plugin_la_UI)

ui_%.h: %.ui
	$(AM_V_at)$(MKDIR_P) "ui"
	$(AM_V_at)rm -f $@ $@.tmp
	$(AM_V_at)echo "#define Q_(a,b) QString::fromUtf8(_(a))" > $@.tmp
	$(uic_verbose)$(UIC) -tr "Q_" $< >> $@.tmp
	$(AM_V_at)sed -e 's/Q_(\"_(\\\"\(.*\)\\\")"/Q_("\1"/' $@.tmp >$@
	$(AM_V_at)rm -f $@.tmp

# Resources

EXTRA_DIST += fonts/README.md

libqt_plugin_la_RES = \
	fonts/DMMono-Regular.ttf \
	fonts/DMMono-LICENSE.txt \
	fonts/Inter-Regular.otf \
	fonts/Inter-Light.otf \
	fonts/Inter-Medium.otf \
	fonts/Inter-SemiBold.otf \
	fonts/Inter-Bold.otf \
	fonts/Inter-Italic.otf \
	fonts/Inter-MediumItalic.otf \
	fonts/Inter-SemiBoldItalic.otf \
	fonts/Inter-BoldItalic.otf \
	fonts/LICENSE.txt \
	pixmaps/VLCIcons.ttf \
	pixmaps/addons/addon_default.svg \
	pixmaps/addons/addon_broken.svg \
	pixmaps/addons/addon_blue.svg \
	pixmaps/addons/addon_cyan.svg \
	pixmaps/addons/addon_green.svg \
	pixmaps/addons/addon_magenta.svg \
	pixmaps/addons/addon_red.svg \
	pixmaps/addons/addon_yellow.svg \
	pixmaps/addons/addon_score.svg \
	pixmaps/icons/active_indicator.svg \
	pixmaps/icons/add.svg \
	pixmaps/icons/ic_album_cover.svg \
	pixmaps/icons/ic_aspect_ratio.svg \
	pixmaps/icons/atob.svg \
	pixmaps/icons/ic_audiosub.svg \
	pixmaps/icons/back.svg \
	pixmaps/icons/ic_fluent_bookmark.svg \
	pixmaps/icons/breadcrumb_prev.svg \
	pixmaps/icons/breadcrumb_sep.svg \
	pixmaps/icons/check.svg \
	pixmaps/icons/chevron-down-dark.svg \
	pixmaps/icons/chevron-down-light.svg \
	pixmaps/icons/chevron-down-dark-disabled.svg \
	pixmaps/icons/chevron-down-light-disabled.svg \
	pixmaps/icons/clear.svg \
	pixmaps/icons/close.svg \
	pixmaps/icons/ic_fluent_full_screen_minimize.svg \
	pixmaps/icons/del.svg \
	pixmaps/icons/download.svg \
	pixmaps/icons/dropzone.svg \
	pixmaps/icons/dvd_menu.svg \
	pixmaps/icons/dvd_next.svg \
	pixmaps/icons/dvd_prev.svg \
	pixmaps/icons/ic_fluent_arrow_eject.svg \
	pixmaps/icons/ellipsis.svg \
	pixmaps/icons/ic_playlist_add.svg \
	pixmaps/icons/expand_inverted.svg \
	pixmaps/icons/expand.svg \
	pixmaps/icons/ic_fluent_options.svg \
	pixmaps/icons/ic_fluent_fast_forward.svg \
	pixmaps/icons/ic_fluent_next_frame.svg \
	pixmaps/icons/ic_fluent_previous_frame.svg \
	pixmaps/icons/ic_fluent_full_screen_maximize.svg \
	pixmaps/icons/ic_fluent_grid.svg \
	pixmaps/icons/history.svg \
	pixmaps/icons/ic_fluent_home.svg \
	pixmaps/icons/ic_fluent_info.svg \
	pixmaps/icons/copy.svg \
	pixmaps/icons/ic_fluent_apps_list.svg \
	pixmaps/icons/ic_fluent_more_vertical.svg \
	pixmaps/icons/multiselect.svg \
	pixmaps/icons/ok.svg \
	pixmaps/icons/ic_fluent_next.svg \
	pixmaps/icons/ic_pause_filled.svg \
	pixmaps/icons/pip.svg \
	pixmaps/icons/ic_playlist_clear.svg \
	pixmaps/icons/ic_playlist.svg \
	pixmaps/icons/ic_fluent_play.svg \
	pixmaps/icons/ic_fluent_play_reverse_filled.svg \
	pixmaps/icons/ic_fluent_arrow_move.svg \
	pixmaps/icons/ic_fluent_chevron_down_24.svg \
	pixmaps/icons/ic_fluent_chevron_left_24.svg \
	pixmaps/icons/ic_fluent_chevron_right_24.svg \
	pixmaps/icons/ic_fluent_chevron_up_24.svg \
	pixmaps/icons/ic_fluent_play_filled.svg \
	pixmaps/icons/podcast.svg \
	pixmaps/icons/ic_fluent_previous.svg \
	pixmaps/icons/profile_new.svg \
	pixmaps/icons/ic_fluent_record.svg \
	pixmaps/icons/remove.svg \
	pixmaps/icons/ic_fluent_cast.svg \
	pixmaps/icons/ic_fluent_arrow_repeat_all.svg \
	pixmaps/icons/ic_fluent_arrow_repeat_1.svg \
	pixmaps/icons/ic_fluent_rewind.svg \
	pixmaps/icons/ic_fluent_search.svg \
	pixmaps/icons/ic_fluent_arrow_shuffle.svg \
	pixmaps/icons/ic_fluent_skip_back_10.svg \
	pixmaps/icons/ic_fluent_skip_forward_10.svg \
	pixmaps/icons/ic_fluent_camera.svg \
	pixmaps/icons/ic_fluent_spacebar.svg \
	pixmaps/icons/ic_fluent_stop.svg \
	pixmaps/icons/stream.svg \
	pixmaps/icons/sync.svg \
	pixmaps/icons/ic_fluent_clock.svg \
	pixmaps/icons/ic_fluent_globe.svg \
	pixmaps/icons/topbar_filter.svg \
	pixmaps/icons/ic_fluent_music_note_2.svg \
	pixmaps/icons/ic_fluent_wifi_1.svg \
	pixmaps/icons/ic_fluent_arrow_sort.svg \
	pixmaps/icons/ic_fluent_filmstrip.svg \
	pixmaps/icons/ic_fluent_chevron_up.svg \
	pixmaps/icons/ic_fluent_chevron_down.svg \
	pixmaps/icons/ic_fluent_tv.svg \
	pixmaps/icons/ic_tvtelx.svg \
	pixmaps/icons/visualization.svg \
	pixmaps/icons/volume_high.svg \
	pixmaps/icons/volume_low.svg \
	pixmaps/icons/volume_medium.svg \
	pixmaps/icons/volume_muted.svg \
	pixmaps/icons/volume_zero.svg \
	pixmaps/icons/window_close.svg \
	pixmaps/icons/window_maximize.svg \
	pixmaps/icons/window_minimize.svg \
	pixmaps/icons/window_restore.svg \
	pixmaps/icons/ic_fluent_arrow_download_24_regular.svg \
	pixmaps/icons/ic_fluent_arrow_sync_24_regular.svg \
	pixmaps/icons/regex.svg \
	pixmaps/icons/ic_fluent_text_change_case_24_regular.svg \
	pixmaps/menu/redesign/play.svg \
	pixmaps/menu/redesign/stop.svg \
	pixmaps/menu/redesign/previous.svg \
	pixmaps/menu/redesign/next.svg \
	pixmaps/menu/redesign/record.svg \
	pixmaps/menu/redesign/hide-ui.svg \
	pixmaps/menu/redesign/playback.svg \
	pixmaps/menu/redesign/video.svg \
	pixmaps/menu/redesign/audio.svg \
	pixmaps/menu/redesign/music.svg \
	pixmaps/menu/redesign/subtitle.svg \
	pixmaps/menu/redesign/settings.svg \
	pixmaps/menu/redesign/playlist.svg \
	pixmaps/menu/redesign/open.svg \
	pixmaps/menu/redesign/quit.svg \
	pixmaps/menu/redesign/remove.svg \
	pixmaps/menu/redesign/refresh.svg \
	pixmaps/menu/add.svg \
	pixmaps/menu/capture-card.svg \
	pixmaps/menu/clear.svg \
	pixmaps/menu/disc.svg \
	pixmaps/menu/download.svg \
	pixmaps/menu/ic_fluent_arrow_eject.svg \
	pixmaps/menu/exit.svg \
	pixmaps/menu/ic_fluent_fast_forward.svg \
	pixmaps/menu/file.svg \
	pixmaps/menu/folder.svg \
	pixmaps/menu/help.svg \
	pixmaps/menu/info.svg \
	pixmaps/menu/media_library.svg \
	pixmaps/menu/messages.svg \
	pixmaps/menu/movie.svg \
	pixmaps/menu/music.svg \
	pixmaps/menu/network.svg \
	pixmaps/menu/ic_playlist.svg \
	pixmaps/menu/ic_fluent_next.svg \
	pixmaps/menu/ic_pause_filled.svg \
	pixmaps/menu/ic_fluent_play_filled.svg \
	pixmaps/menu/preferences.svg \
	pixmaps/menu/ic_fluent_previous.svg \
	pixmaps/menu/profile_new.svg \
	pixmaps/menu/ic_fluent_record.svg \
	pixmaps/menu/remove.svg \
	pixmaps/menu/ic_fluent_arrow_repeat_all.svg \
	pixmaps/menu/repeat_off.svg \
	pixmaps/menu/ic_fluent_arrow_repeat_1.svg \
	pixmaps/menu/ic_fluent_rewind.svg \
	pixmaps/menu/search_clear.svg \
	pixmaps/menu/ic_fluent_options.svg \
	pixmaps/menu/ic_fluent_skip_back_10.svg \
	pixmaps/menu/ic_fluent_skip_forward_10.svg \
	pixmaps/menu/ic_fluent_arrow_shuffle.svg \
	pixmaps/menu/ic_fluent_stop.svg \
	pixmaps/menu/stream.svg \
	pixmaps/menu/sync.svg \
	pixmaps/menu/update.svg \
	pixmaps/menu/volume-high.svg \
	pixmaps/menu/volume-low.svg \
	pixmaps/menu/volume-muted.svg \
	pixmaps/misc/duskscape.png \
	pixmaps/misc/vlccraft.svg \
	pixmaps/misc/new_indicator.svg \
	pixmaps/misc/theme_dark.svg \
	pixmaps/misc/theme_daynight.svg \
	pixmaps/misc/theme_light.svg \
	pixmaps/misc/wait1.svg \
	pixmaps/misc/wait2.svg \
	pixmaps/misc/wait3.svg \
	pixmaps/misc/wait4.svg \
	pixmaps/misc/volume-slider-inside.svg \
	pixmaps/misc/volume-slider-outside.svg \
	pixmaps/placeholder/add_service.svg \
	pixmaps/placeholder/noart.png \
	pixmaps/placeholder/noart_album.svg \
	pixmaps/placeholder/noart_albumCover.svg \
	pixmaps/placeholder/noart_artist.svg \
	pixmaps/placeholder/noart_artistCover.svg \
	pixmaps/placeholder/noart_artist_small.svg \
	pixmaps/placeholder/noart_videoCover.svg \
	pixmaps/prefs/advprefs_audio.svg \
	pixmaps/prefs/advprefs_codec.svg \
	pixmaps/prefs/advprefs_extended.svg \
	pixmaps/prefs/advprefs_intf.svg \
	pixmaps/prefs/advprefs_playlist.svg \
	pixmaps/prefs/advprefs_sout.svg \
	pixmaps/prefs/advprefs_video.svg \
	pixmaps/prefs/sample_complete.png \
	pixmaps/prefs/sample_minimal.png \
	pixmaps/prefs/sample_skins.png \
	pixmaps/prefs/spref_audio.png \
	pixmaps/prefs/spref_hotkeys.png \
	pixmaps/prefs/spref_input.png \
	pixmaps/prefs/spref_interface.png \
	pixmaps/prefs/spref_medialibrary.png \
	pixmaps/prefs/spref_subtitles.png \
	pixmaps/prefs/spref_video.png \
	pixmaps/sd/assembleenationale.svg \
	pixmaps/sd/capture-card.svg \
	pixmaps/sd/directory.svg \
	pixmaps/sd/disc.svg \
	pixmaps/sd/file.svg \
	pixmaps/sd/fmc.svg \
	pixmaps/sd/frenchtv.svg \
	pixmaps/sd/harddisk.svg \
	pixmaps/sd/icecast.svg \
	pixmaps/sd/jamendo.svg \
	pixmaps/sd/katsomo.svg \
	pixmaps/sd/lan.svg \
	pixmaps/sd/library.svg \
	pixmaps/sd/metachannels.svg \
	pixmaps/sd/mtp.svg \
	pixmaps/sd/network.svg \
	pixmaps/sd/node.svg \
	pixmaps/sd/pictures.svg \
	pixmaps/sd/playlist.svg \
	pixmaps/sd/podcast.svg \
	pixmaps/sd/radio.svg \
	pixmaps/sd/screen.svg \
	pixmaps/sd/stream.svg \
	pixmaps/sd/unknown.svg

if HAVE_WIN32
libqt_plugin_la_RES += \
	pixmaps/win7/pause.svg \
	pixmaps/win7/prev.svg \
	pixmaps/win7/next.svg \
	pixmaps/win7/play.svg
endif

# QML modules
#
# Each QML module has a small section below. To add a new module "foo", append
# a section following this template:
#
#   libqml_module_foo_a_Module     = VLC.Foo
#   libqml_module_foo_a_ModulePath = VLC/Foo
#   libqml_module_foo_a_CXXFLAGS   = $(libqt_plugin_la_CXXFLAGS)
#   libqml_module_foo_a_CPPFLAGS   = $(libqt_plugin_la_CPPFLAGS)
#   libqml_module_foo_a_SOURCES    = $(QML_MODULE_foo_SRC)
#   libqml_module_foo_a_QML 			 = foo/qml/Bar.qml # ...
#   libqml_module_foo_a_Singleton_QML  = foo/qml/SingletonBar.qml # only when there are Singletons
#   nodist_libqml_module_foo_a_SOURCES = foo/qmlassets.cpp $(QML_MODULE_foo_NODIST_EXTRA)
#   QML_MODULE_LIBS += libqml_module_foo.a
#
# When exposing singletons, list those QML files in the proper variable so that
# they are declared as singletons in the generated qmldir.
#
# Then:
#   1. Add "foo" to libqt_plugin_la_QML_MODULES.
#   2. Add the QML file lists to libqt_plugin_la_ALL_QML.
#   3. Add a QML_MODULE_foo_SRC / QML_MODULE_foo_NODIST_EXTRA pair to the
#      "if HAVE_QMLCACHEGEN" block below.
#
# The import path for QML modules is located in `qmlimportdir`, which can
# be used to configure `qmlls`. If you use Qt Creator, you may create
# `.qmlls.ini` file with `importPaths` entry pointing to `qmlimportdir`.
noinst_LIBRARIES =
QML_MODULE_LIBS =

libqml_module_dialogs_a_Module = VLC.Dialogs
libqml_module_dialogs_a_ModulePath = VLC/Dialogs
libqml_module_dialogs_a_CXXFLAGS = $(libqt_plugin_la_CXXFLAGS)
libqml_module_dialogs_a_CPPFLAGS = $(libqt_plugin_la_CPPFLAGS)
libqml_module_dialogs_a_QML = \
	dialogs/dialogs/qml/CustomDialog.qml \
	dialogs/dialogs/qml/Dialogs.qml \
	dialogs/dialogs/qml/ModalDialog.qml \
	dialogs/dialogs/qml/MessageNotice.qml \
	dialogs/dialogs/qml/WindowDialog.qml \
	dialogs/toolbar/qml/EditorDNDDelegate.qml \
	dialogs/toolbar/qml/EditorDNDView.qml\
	dialogs/toolbar/qml/EditorDummyButton.qml \
	dialogs/toolbar/qml/EditorTabButton.qml \
	dialogs/toolbar/qml/ToolbarEditor.qml \
	dialogs/toolbar/qml/ToolbarEditorDialog.qml \
	dialogs/toolbar/qml/ToolbarEditorButtonList.qml
libqml_module_dialogs_a_Singleton_QML =
libqml_module_dialogs_a_SOURCES = $(QML_MODULE_dialogs_SRC)
nodist_libqml_module_dialogs_a_SOURCES = dialogs/qmlassets.cpp $(QML_MODULE_dialogs_NODIST_EXTRA)
QML_MODULE_LIBS += libqml_module_dialogs.a

libqml_module_maininterface_a_Module = VLC.MainInterface
libqml_module_maininterface_a_ModulePath = VLC/MainInterface
libqml_module_maininterface_a_CXXFLAGS = $(libqt_plugin_la_CXXFLAGS)
libqml_module_maininterface_a_CPPFLAGS = $(libqt_plugin_la_CPPFLAGS)
libqml_module_maininterface_a_QML = \
	maininterface/qml/MenuTopbar.qml \
	maininterface/qml/LocalTopbar.qml \
	maininterface/qml/MainInterface.qml \
	maininterface/qml/MainViewLoader.qml \
	maininterface/qml/MainDisplay.qml \
	maininterface/qml/SideNavigationPane.qml \
	maininterface/qml/SideNavigationDelegate.qml \
	maininterface/qml/NoMedialibHome.qml \
	maininterface/qml/OpenFileSplitButton.qml

if QT_UPDATE_CHECK
libqml_module_maininterface_a_QML += maininterface/qml/UpdatePane.qml
endif

libqml_module_maininterface_a_Singleton_QML =
libqml_module_maininterface_a_SOURCES = $(QML_MODULE_maininterface_SRC)
nodist_libqml_module_maininterface_a_SOURCES = maininterface/qmlassets.cpp $(QML_MODULE_maininterface_NODIST_EXTRA)
QML_MODULE_LIBS += libqml_module_maininterface.a

libqml_module_medialibrary_a_Module = VLC.MediaLibrary
libqml_module_medialibrary_a_ModulePath = VLC/MediaLibrary
libqml_module_medialibrary_a_CXXFLAGS = $(libqt_plugin_la_CXXFLAGS)
libqml_module_medialibrary_a_CPPFLAGS = $(libqt_plugin_la_CPPFLAGS)
libqml_module_medialibrary_a_QML = \
	medialibrary/qml/ArtistTopBanner.qml \
	medialibrary/qml/AudioGridItem.qml \
	medialibrary/qml/HomeDisplay.qml \
	medialibrary/qml/HomePage.qml \
	medialibrary/qml/MediaView.qml \
	medialibrary/qml/VideoGroupDisplay.qml \
	medialibrary/qml/MusicAlbums.qml \
	medialibrary/qml/MusicAlbumsDisplay.qml \
	medialibrary/qml/MusicAlbumsGridExpandDelegate.qml \
	medialibrary/qml/MusicArtist.qml \
	medialibrary/qml/MusicArtistDelegate.qml \
	medialibrary/qml/MusicArtistsAlbums.qml \
	medialibrary/qml/MusicAllArtists.qml \
	medialibrary/qml/MusicArtistsDisplay.qml \
	medialibrary/qml/MusicDisplay.qml \
	medialibrary/qml/MusicGenres.qml \
	medialibrary/qml/MusicGenresDisplay.qml \
	medialibrary/qml/MusicPlaylistsDisplay.qml \
	medialibrary/qml/MusicTrackListDisplay.qml \
	medialibrary/qml/MusicTracksDisplay.qml \
	medialibrary/qml/UrlListDisplay.qml \
	medialibrary/qml/VideoDisplay.qml \
	medialibrary/qml/VideoAll.qml \
	medialibrary/qml/VideoAllDisplay.qml \
	medialibrary/qml/VideoAllSubDisplay.qml \
	medialibrary/qml/PlaylistMediaList.qml \
	medialibrary/qml/PlaylistMedia.qml \
	medialibrary/qml/PlaylistMediaDisplay.qml \
	medialibrary/qml/VideoPlaylistsDisplay.qml \
	medialibrary/qml/VideoGridItem.qml \
	medialibrary/qml/VideoInfoExpandPanel.qml \
	medialibrary/qml/VideoListDisplay.qml \
	medialibrary/qml/VideoGridDisplay.qml \
	medialibrary/qml/MusicAlbumSectionDelegate.qml \
	medialibrary/qml/MLGlobalShortcuts.qml \
	medialibrary/qml/Bookmarks.qml \
	medialibrary/qml/MLContextMenu.qml \
	medialibrary/qml/MLDragItem.qml \
	medialibrary/qml/MLTableColumns.qml \
	medialibrary/qml/ScanProgressBar.qml
libqml_module_medialibrary_a_Singleton_QML =
libqml_module_medialibrary_a_SOURCES = $(QML_MODULE_medialibrary_SRC)
nodist_libqml_module_medialibrary_a_SOURCES = medialibrary/qmlassets.cpp $(QML_MODULE_medialibrary_NODIST_EXTRA)
QML_MODULE_LIBS += libqml_module_medialibrary.a

libqml_module_menus_a_Module = VLC.Menus
libqml_module_menus_a_ModulePath = VLC/Menus
libqml_module_menus_a_CXXFLAGS = $(libqt_plugin_la_CXXFLAGS)
libqml_module_menus_a_CPPFLAGS = $(libqt_plugin_la_CPPFLAGS)
libqml_module_menus_a_QML = \
	menus/qml/GlobalShortcuts.qml \
	menus/qml/Menubar.qml \
	menus/qml/ShortcutExt.qml
libqml_module_menus_a_Singleton_QML =
libqml_module_menus_a_SOURCES = $(QML_MODULE_menus_SRC)
nodist_libqml_module_menus_a_SOURCES = menus/qmlassets.cpp $(QML_MODULE_menus_NODIST_EXTRA)
QML_MODULE_LIBS += libqml_module_menus.a

libqml_module_network_a_Module = VLC.Network
libqml_module_network_a_ModulePath = VLC/Network
libqml_module_network_a_CXXFLAGS = $(libqt_plugin_la_CXXFLAGS)
libqml_module_network_a_CPPFLAGS = $(libqt_plugin_la_CPPFLAGS)
libqml_module_network_a_QML = \
	network/qml/AddressbarButton.qml \
	network/qml/BrowseDeviceView.qml \
	network/qml/BrowseDisplay.qml \
	network/qml/BrowseHomeDisplay.qml \
	network/qml/BrowseTreeDisplay.qml \
	network/qml/BrowseTreeHeader.qml \
	network/qml/DiscoverDisplay.qml \
	network/qml/DiscoverUrlDisplay.qml \
	network/qml/NetworkAddressbar.qml \
	network/qml/NetworkGridItem.qml \
	network/qml/NetworkThumbnailItem.qml \
	network/qml/ServicesHomeDisplay.qml \
	network/qml/ServicesManage.qml \
	network/qml/ServicesSources.qml
libqml_module_network_a_Singleton_QML =
libqml_module_network_a_SOURCES = $(QML_MODULE_network_SRC)
nodist_libqml_module_network_a_SOURCES = network/qmlassets.cpp $(QML_MODULE_network_NODIST_EXTRA)
QML_MODULE_LIBS += libqml_module_network.a

libqml_module_player_a_Module = VLC.Player
libqml_module_player_a_ModulePath = VLC/Player
libqml_module_player_a_CXXFLAGS = $(libqt_plugin_la_CXXFLAGS)
libqml_module_player_a_CPPFLAGS = $(libqt_plugin_la_CPPFLAGS)
libqml_module_player_a_QML = \
	player/qml/ControlBar.qml \
	player/qml/redesign/RedesignBookmarks.qml \
	player/qml/redesign/RedesignBookmarksView.qml \
	player/qml/redesign/RedesignChaptersView.qml \
	player/qml/redesign/RedesignSeriesMetadata.qml \
	player/qml/redesign/RedesignQueuePanel.qml \
	player/qml/redesign/RedesignLibrary.qml \
	player/qml/redesign/RedesignLibraryUnavailable.qml \
	player/qml/redesign/RedesignPlayer.qml \
	player/qml/redesign/RedesignPlayerLayout.qml \
	player/qml/redesign/RedesignPlayerChrome.qml \
	player/qml/redesign/RedesignCustomizationCatalog.qml \
	player/qml/redesign/RedesignCustomizationEditor.qml \
	player/qml/redesign/RedesignExtraControl.qml \
	player/qml/redesign/RedesignMediaFavorite.qml \
	player/qml/redesign/RedesignPlayerFavorite.qml \
	player/qml/redesign/RedesignPreferencesCatalog.qml \
	player/qml/redesign/RedesignPreferenceRow.qml \
	player/qml/redesign/RedesignComboBox.qml \
	player/qml/redesign/RedesignEqualizer.qml \
	player/qml/redesign/RedesignSpatializer.qml \
	player/qml/redesign/RedesignStartupVolume.qml \
	player/qml/redesign/RedesignConfirmationDialog.qml \
	player/qml/redesign/RedesignGotoTimeDialog.qml \
	player/qml/redesign/RedesignIdentityDialog.qml \
	player/qml/redesign/RedesignTime.qml \
	player/qml/redesign/RedesignNetworkDialog.qml \
	player/qml/redesign/RedesignPlaylistDialog.qml \
	player/qml/redesign/RedesignPlaylistProperties.qml \
	player/qml/redesign/RedesignPlaylistTrackTarget.qml \
	player/qml/redesign/RedesignTrackAssignmentDialog.qml \
	player/qml/redesign/RedesignSubtitleProviderSetup.qml \
	player/qml/redesign/RedesignSubtitleSourcePreferences.qml \
	player/qml/redesign/RedesignAddons.qml \
	player/qml/redesign/RedesignAddonChild.qml \
	player/qml/redesign/RedesignAddonField.qml \
	player/qml/redesign/RedesignAccountSetupDialog.qml \
	player/qml/redesign/RedesignAddonManagement.qml \
	player/qml/redesign/RedesignAddonDiscovery.qml \
	player/qml/redesign/RedesignAddonDiscoveryWindow.qml \
	player/qml/redesign/RedesignAddonSessions.qml \
	player/qml/redesign/RedesignAddonSelection.qml \
	player/qml/redesign/RedesignAddonRecovery.qml \
	player/qml/redesign/RedesignAddonNode.qml \
	player/qml/redesign/RedesignAddonAssetImage.qml \
	player/qml/redesign/RedesignAddonFeatureDemand.qml \
	player/qml/redesign/RedesignAddonProviders.qml \
	player/qml/redesign/RedesignAddonSettings.qml \
	player/qml/redesign/RedesignAddonSettingsDialog.qml \
	player/qml/redesign/RedesignAddonTheme.qml \
	player/qml/redesign/RedesignAddonThemeSelector.qml \
	player/qml/redesign/RedesignGeneralAppearance.qml \
	player/qml/redesign/RedesignAddonTrackPreparation.qml \
	player/qml/redesign/RedesignAddonView.qml \
	player/qml/redesign/RedesignAddonMount.qml \
	player/qml/redesign/RedesignAddonPanel.qml \
	player/qml/redesign/RedesignAddonPermissions.qml \
	player/qml/redesign/RedesignAddonUpdates.qml \
	player/qml/redesign/RedesignAddonBrowse.qml \
	player/qml/redesign/RedesignAddonSections.qml \
	player/qml/redesign/RedesignAddonSurface.qml \
	player/qml/redesign/RedesignAddonReplacements.qml \
	player/qml/redesign/RedesignAddonWindow.qml \
	player/qml/redesign/RedesignAddonVisualizerSelector.qml \
	player/qml/redesign/AddonUi.js \
	player/qml/redesign/AddonSelectionContracts.js \
	player/qml/redesign/AddonTheme.js \
	player/qml/redesign/RedesignPlugins.qml \
	player/qml/redesign/RedesignTrackAssignments.qml \
	player/qml/redesign/RedesignFolderInfo.qml \
	player/qml/redesign/RedesignPodcastInfo.qml \
	player/qml/redesign/RedesignAddToPlaylistDialog.qml \
	player/qml/redesign/RedesignAddToPlaylist.qml \
	player/qml/redesign/RedesignNetworkStreams.qml \
	player/qml/redesign/RedesignNetworkStreamLibrary.qml \
	player/qml/redesign/RedesignPreferencesWindow.qml \
	player/qml/redesign/RedesignSettingSlider.qml \
	player/qml/redesign/RedesignSleepTimer.qml \
	player/qml/redesign/RedesignModelChoice.qml \
	player/qml/redesign/RedesignPlaybackSettings.qml \
	player/qml/redesign/RedesignTrackDefaults.qml \
	player/qml/redesign/RedesignAudioSettings.qml \
	player/qml/redesign/RedesignSubtitleSettings.qml \
	player/qml/redesign/RedesignVideoSettings.qml \
	player/qml/redesign/RedesignOnboardingView.qml \
	player/qml/redesign/RedesignOnboardingWindow.qml \
	player/qml/redesign/RedesignFilterSection.qml \
	player/qml/redesign/RedesignSwitchRow.qml \
	player/qml/redesign/RedesignStatistics.qml \
	player/qml/redesign/RedesignSettings.qml \
	player/qml/redesign/RedesignPlayerPreset.qml \
	player/qml/redesign/RedesignTrackPopup.qml \
	player/qml/redesign/RedesignShortcutEditor.qml \
	player/qml/redesign/RedesignShortcuts.qml \
	player/qml/redesign/RedesignTracks.qml \
	player/qml/redesign/RedesignButton.qml \
	player/qml/redesign/RedesignMediaButton.qml \
	player/qml/redesign/RedesignToolTip.qml \
	player/qml/redesign/RedesignIcon.qml \
	player/qml/redesign/RedesignSvg.qml \
	player/qml/redesign/RedesignActionMenu.qml \
	player/qml/redesign/RedesignSurfaceBackdrop.qml \
	player/qml/redesign/RedesignSoftwareShadow.qml \
	player/qml/redesign/RedesignDialogSurface.qml \
	player/qml/redesign/RedesignSeparator.qml \
	player/qml/redesign/RedesignSettingsDialog.qml \
	player/qml/redesign/RedesignLibraryArtwork.qml \
	player/qml/redesign/RedesignMusicScene.qml \
	player/qml/redesign/RedesignAudioArtwork.qml \
	player/qml/redesign/RedesignLibraryView.qml \
	player/qml/redesign/RedesignBreadcrumbs.qml \
	player/qml/redesign/RedesignLibraryPath.qml \
	player/qml/redesign/RedesignLibraryPins.qml \
	player/qml/redesign/RedesignLibraryNavigation.qml \
	player/qml/redesign/RedesignHomeView.qml \
	player/qml/redesign/RedesignLibraryDrag.qml \
	player/qml/redesign/RedesignLibraryVisits.qml \
	player/qml/redesign/RedesignLibrarySort.qml \
	player/qml/redesign/RedesignMenu.qml \
	player/qml/redesign/RedesignRecentMenuModel.qml \
	player/qml/redesign/RedesignPlayerView.qml \
	player/qml/redesign/RedesignQueue.qml \
	player/qml/redesign/RedesignSeekBar.qml \
	player/qml/redesign/RedesignSeekThumbnail.qml \
	player/qml/redesign/RedesignPlayerSeekBar.qml \
	player/qml/redesign/RedesignMiniPlayer.qml \
	player/qml/redesign/RedesignTheme.qml \
	player/qml/redesign/RedesignVolume.qml \
	player/qml/PlaybackSpeed.qml \
	player/qml/LyricsFlickable.qml \
	player/qml/MiniPlayer.qml \
	player/qml/PIPPlayer.qml \
	player/qml/PlayerView.qml \
	player/qml/PlayerControlLayout.qml \
	player/qml/PlayerPlaylistVisibilityFSM.qml \
	player/qml/PlayerToolbarVisibilityFSM.qml \
	player/qml/MinimalView.qml \
	player/qml/ResumeDialog.qml \
	player/qml/SliderBar.qml \
	player/qml/TopBar.qml \
	player/qml/TracksMenu.qml \
	player/qml/TracksPage.qml \
	player/qml/TracksPageAudio.qml \
	player/qml/TracksPageSpeed.qml \
	player/qml/TracksPageSubtitle.qml \
	player/qml/TracksListPage.qml \
	player/qml/ControlLayout.qml \
	player/qml/ControlRepeater.qml \
	player/qml/NavigationBox.qml

libqml_module_player_a_Singleton_QML = \
	player/qml/PlayerControlbarControls.qml
libqml_module_player_a_SOURCES = $(QML_MODULE_player_SRC)
nodist_libqml_module_player_a_SOURCES = player/qmlassets.cpp $(QML_MODULE_player_NODIST_EXTRA)
QML_MODULE_LIBS += libqml_module_player.a

libqml_module_playercontrols_a_Module = VLC.PlayerControls
libqml_module_playercontrols_a_ModulePath = VLC/PlayerControls
libqml_module_playercontrols_a_CXXFLAGS = $(libqt_plugin_la_CXXFLAGS)
libqml_module_playercontrols_a_CPPFLAGS = $(libqt_plugin_la_CPPFLAGS)
libqml_module_playercontrols_a_QML = \
	player/qml/controlbarcontrols/HighResolutionTimeWidget.qml \
	player/qml/controlbarcontrols/ArtworkInfoWidget.qml \
	player/qml/controlbarcontrols/AspectRatioWidget.qml \
	player/qml/controlbarcontrols/AtoBButton.qml \
	player/qml/controlbarcontrols/BackButton.qml \
	player/qml/controlbarcontrols/BookmarkButton.qml \
	player/qml/controlbarcontrols/ChapterNextButton.qml \
	player/qml/controlbarcontrols/ChapterPreviousButton.qml \
	player/qml/controlbarcontrols/DvdMenuButton.qml \
	player/qml/controlbarcontrols/ExpandingSpacerWidget.qml \
	player/qml/controlbarcontrols/ExtendedSettingsButton.qml \
	player/qml/controlbarcontrols/FasterButton.qml \
	player/qml/controlbarcontrols/FrameNextButton.qml \
	player/qml/controlbarcontrols/FramePrevButton.qml \
	player/qml/controlbarcontrols/FullscreenButton.qml \
	player/qml/controlbarcontrols/InfoButton.qml \
	player/qml/controlbarcontrols/LangButton.qml \
	player/qml/controlbarcontrols/LoopButton.qml \
	player/qml/controlbarcontrols/MenuButton.qml \
	player/qml/controlbarcontrols/NavigationBoxButton.qml \
	player/qml/controlbarcontrols/NavigationWidget.qml \
	player/qml/controlbarcontrols/NextButton.qml \
	player/qml/controlbarcontrols/OpenButton.qml \
	player/qml/controlbarcontrols/PlaybackSpeedButton.qml \
	player/qml/controlbarcontrols/PlayButton.qml \
	player/qml/controlbarcontrols/PlayerSwitchButton.qml \
	player/qml/controlbarcontrols/PlaylistButton.qml \
	player/qml/controlbarcontrols/PreviousButton.qml \
	player/qml/controlbarcontrols/ProgramButton.qml \
	player/qml/controlbarcontrols/QuitButton.qml \
	player/qml/controlbarcontrols/RandomButton.qml \
	player/qml/controlbarcontrols/RendererButton.qml \
	player/qml/controlbarcontrols/RecordButton.qml \
	player/qml/controlbarcontrols/ReverseButton.qml \
	player/qml/controlbarcontrols/SkipBackButton.qml \
	player/qml/controlbarcontrols/SkipForwardButton.qml \
	player/qml/controlbarcontrols/SlowerButton.qml \
	player/qml/controlbarcontrols/SnapshotButton.qml \
	player/qml/controlbarcontrols/SpacerWidget.qml \
	player/qml/controlbarcontrols/StopButton.qml \
	player/qml/controlbarcontrols/TeletextButton.qml \
	player/qml/controlbarcontrols/TeletextColorButton.qml \
	player/qml/controlbarcontrols/TeletextWidget.qml \
	player/qml/controlbarcontrols/VolumeWidget.qml \
	player/qml/controlbarcontrols/VolumeWidgetLegacy.qml \
	player/qml/controlbarcontrols/Fallback.qml
libqml_module_playercontrols_a_Singleton_QML =
libqml_module_playercontrols_a_SOURCES = $(QML_MODULE_playercontrols_SRC)
nodist_libqml_module_playercontrols_a_SOURCES = playercontrols/qmlassets.cpp $(QML_MODULE_playercontrols_NODIST_EXTRA)
QML_MODULE_LIBS += libqml_module_playercontrols.a

libqml_module_playlist_a_Module = VLC.Playlist
libqml_module_playlist_a_ModulePath = VLC/Playlist
libqml_module_playlist_a_CXXFLAGS = $(libqt_plugin_la_CXXFLAGS)
libqml_module_playlist_a_CPPFLAGS = $(libqt_plugin_la_CPPFLAGS)
libqml_module_playlist_a_QML = \
	playlist/qml/PlaylistDelegate.qml \
	playlist/qml/PlaylistPane.qml \
	playlist/qml/PlaylistDetachedWindow.qml
libqml_module_playlist_a_Singleton_QML =
libqml_module_playlist_a_SOURCES = $(QML_MODULE_playlist_SRC)
nodist_libqml_module_playlist_a_SOURCES = playlist/qmlassets.cpp $(QML_MODULE_playlist_NODIST_EXTRA)
QML_MODULE_LIBS += libqml_module_playlist.a

libqml_module_style_a_Module = VLC.Style
libqml_module_style_a_ModulePath = VLC/Style
libqml_module_style_a_CXXFLAGS = $(libqt_plugin_la_CXXFLAGS)
libqml_module_style_a_CPPFLAGS = $(libqt_plugin_la_CPPFLAGS)
libqml_module_style_a_QML =
libqml_module_style_a_Singleton_QML = \
	style/qml/AcrylicController.qml \
	style/qml/VLCStyle.qml
libqml_module_style_a_SOURCES = $(QML_MODULE_style_SRC)
nodist_libqml_module_style_a_SOURCES = style/qmlassets.cpp $(QML_MODULE_style_NODIST_EXTRA)
QML_MODULE_LIBS += libqml_module_style.a

libqml_module_util_a_Module = VLC.Util
libqml_module_util_a_ModulePath = VLC/Util
libqml_module_util_a_CXXFLAGS = $(libqt_plugin_la_CXXFLAGS)
libqml_module_util_a_CPPFLAGS = $(libqt_plugin_la_CPPFLAGS)
libqml_module_util_a_QML = \
	util/qml/ModelSortSettingHandler.qml \
	util/qml/DefaultFlickableScrollHandler.qml \
	util/qml/ViewDragAutoScrollHandler.qml \
	util/qml/FSM.qml \
	util/qml/FSMState.qml \
	util/qml/NativeMenu.qml \
	util/qml/FadeControllerStateGroup.qml \
	util/qml/GridSizeHelper.qml \
	util/qml/DelayedBehavior.qml \
	util/qml/DelegateTouchTapHandler.qml
libqml_module_util_a_Singleton_QML = \
	util/qml/Helpers.qml
libqml_module_util_a_SOURCES = $(QML_MODULE_util_SRC)
nodist_libqml_module_util_a_SOURCES = util/qmlassets.cpp $(QML_MODULE_util_NODIST_EXTRA)
QML_MODULE_LIBS += libqml_module_util.a

libqml_module_widgets_a_Module = VLC.Widgets
libqml_module_widgets_a_ModulePath = VLC/Widgets
libqml_module_widgets_a_CXXFLAGS = $(libqt_plugin_la_CXXFLAGS)
libqml_module_widgets_a_CPPFLAGS = $(libqt_plugin_la_CPPFLAGS)
libqml_module_widgets_a_QML = \
	widgets/qml/LabelExt.qml \
	widgets/qml/ActionButtonOverlay.qml \
	widgets/qml/ActionButtonPrimary.qml \
	widgets/qml/BannerTabButton.qml \
	widgets/qml/BannerCone.qml \
	widgets/qml/BusyIndicatorExt.qml \
	widgets/qml/CaptionLabel.qml \
	widgets/qml/CheckButton.qml \
	widgets/qml/CheckedDelegate.qml \
	widgets/qml/ComboBoxExt.qml \
	widgets/qml/AcrylicBackground.qml \
	widgets/qml/FloatingNotification.qml \
	widgets/qml/AnimatedBackground.qml \
	widgets/qml/CSDThemeButton.qml \
	widgets/qml/CSDThemeButtonSet.qml \
	widgets/qml/CSDWindowButton.qml \
	widgets/qml/CSDWindowButtonSet.qml \
	widgets/qml/CSDTitlebarTapNDrapHandler.qml \
	widgets/qml/CSDMouseStealer.qml \
	widgets/qml/CurrentIndicator.qml \
	widgets/qml/DragItem.qml \
	widgets/qml/DrawerExt.qml \
	widgets/qml/ExpandGridView.qml \
	widgets/qml/ExpandGridItemView.qml \
	widgets/qml/EmptyLabel.qml \
	widgets/qml/EmptyLabelButton.qml \
	widgets/qml/EmptyLabelHint.qml \
	widgets/qml/GridItem.qml \
	widgets/qml/GridSortFilterControls.qml \
	widgets/qml/HorizontalResizeHandle.qml \
	widgets/qml/IconLabel.qml \
	widgets/qml/IconButton.qml \
	widgets/qml/IconToolButton.qml \
	widgets/qml/IconTrackButton.qml \
	widgets/qml/ImageToolButton.qml \
	widgets/qml/ListViewExt.qml \
	widgets/qml/TableViewExt.qml \
	widgets/qml/TableViewDelegateExt.qml \
	widgets/qml/TableRowDelegate.qml \
	widgets/qml/TableHeaderDelegate.qml \
	widgets/qml/DefaultShadow.qml \
	widgets/qml/ListLabel.qml \
	widgets/qml/MediaCover.qml \
	widgets/qml/SubtitleLabel.qml \
	widgets/qml/MenuCaption.qml \
	widgets/qml/MenuLabel.qml \
	widgets/qml/NavigableCol.qml \
	widgets/qml/NavigableRow.qml \
	widgets/qml/PlayCover.qml \
	widgets/qml/RoundButtonExt.qml \
	widgets/qml/ScaledImage.qml \
	widgets/qml/TextAutoScroller.qml \
	widgets/qml/SearchBox.qml \
	widgets/qml/SliderExt.qml \
	widgets/qml/SortControl.qml \
	widgets/qml/SplitButton.qml \
	widgets/qml/SpinBoxExt.qml \
	widgets/qml/StackViewExt.qml \
	widgets/qml/PageLoader.qml \
	widgets/qml/PageExt.qml \
	widgets/qml/ButtonExt.qml \
	widgets/qml/TableColumns.qml \
	widgets/qml/TextFieldExt.qml \
	widgets/qml/TextToolButton.qml \
	widgets/qml/TrackDelayButton.qml \
	widgets/qml/VideoProgressBar.qml \
	widgets/qml/VideoQualityLabels.qml \
	widgets/qml/ListSubtitleLabel.qml \
	widgets/qml/PointingTooltip.qml \
	widgets/qml/FrostedGlassEffect.qml \
	widgets/qml/ToolTipExt.qml \
	widgets/qml/DropShadowImage.qml \
	widgets/qml/DoubleShadow.qml \
	widgets/qml/FadingEdge.qml \
	widgets/qml/FadingEdgeForItemView.qml \
	widgets/qml/PopupIconToolButton.qml \
	widgets/qml/PartialEffect.qml \
	widgets/qml/ViewHeader.qml \
	widgets/qml/ProgressIndicator.qml \
	widgets/qml/ImageExt.qml \
	widgets/qml/EnhancedImageExt.qml \
	widgets/qml/ScrollBarExt.qml \
	widgets/qml/FastBlend.qml \
	widgets/qml/RadioButtonExt.qml \
	widgets/qml/RoundedRectangleShadow.qml \
	widgets/qml/VoronoiSnow.qml \
	widgets/qml/DualKawaseBlur.qml \
	widgets/qml/BackdropBlur.qml \
	widgets/qml/CheckBoxExt.qml \
	widgets/qml/ProgressBarExt.qml \
	widgets/qml/DefaultShaderEffect.qml

if HAVE_QT_QUICK_PRIVATE
libqt_plugin_la_CXXFLAGS += -DQT_QUICK_PRIVATE

libqt_plugin_la_SOURCES += \
	widgets/native/shadereffectext.hpp
nodist_libqt_plugin_la_SOURCES += \
	widgets/native/shadereffectext.moc.cpp
else
libqml_module_widgets_a_QML += widgets/qml/ShaderEffectExt.qml
endif

libqml_module_widgets_a_Singleton_QML =
libqml_module_widgets_a_SOURCES = $(QML_MODULE_widgets_SRC)
nodist_libqml_module_widgets_a_SOURCES = widgets/qmlassets.cpp $(QML_MODULE_widgets_NODIST_EXTRA)
QML_MODULE_LIBS += libqml_module_widgets.a

if ENABLE_QT
libqt_plugin_la_LIBADD += $(QML_MODULE_LIBS)
noinst_LIBRARIES += $(QML_MODULE_LIBS)
endif

if HAVE_QMLCACHEGEN
QML_MODULE_dialogs_SRC = $(libqml_module_dialogs_a_QML) $(libqml_module_dialogs_a_Singleton_QML)
QML_MODULE_dialogs_NODIST_EXTRA = dialogs/qmlcache_loader.cpp
QML_MODULE_maininterface_SRC = $(libqml_module_maininterface_a_QML) $(libqml_module_maininterface_a_Singleton_QML)
QML_MODULE_maininterface_NODIST_EXTRA = maininterface/qmlcache_loader.cpp
QML_MODULE_medialibrary_SRC = $(libqml_module_medialibrary_a_QML) $(libqml_module_medialibrary_a_Singleton_QML)
QML_MODULE_medialibrary_NODIST_EXTRA = medialibrary/qmlcache_loader.cpp
QML_MODULE_menus_SRC = $(libqml_module_menus_a_QML) $(libqml_module_menus_a_Singleton_QML)
QML_MODULE_menus_NODIST_EXTRA = menus/qmlcache_loader.cpp
QML_MODULE_network_SRC = $(libqml_module_network_a_QML) $(libqml_module_network_a_Singleton_QML)
QML_MODULE_network_NODIST_EXTRA = network/qmlcache_loader.cpp
QML_MODULE_player_SRC = $(libqml_module_player_a_QML) $(libqml_module_player_a_Singleton_QML)
QML_MODULE_player_NODIST_EXTRA = player/qmlcache_loader.cpp
QML_MODULE_playercontrols_SRC = $(libqml_module_playercontrols_a_QML) $(libqml_module_playercontrols_a_Singleton_QML)
QML_MODULE_playercontrols_NODIST_EXTRA = playercontrols/qmlcache_loader.cpp
QML_MODULE_playlist_SRC = $(libqml_module_playlist_a_QML) $(libqml_module_playlist_a_Singleton_QML)
QML_MODULE_playlist_NODIST_EXTRA = playlist/qmlcache_loader.cpp
QML_MODULE_style_SRC = $(libqml_module_style_a_QML) $(libqml_module_style_a_Singleton_QML)
QML_MODULE_style_NODIST_EXTRA = style/qmlcache_loader.cpp
QML_MODULE_util_SRC = $(libqml_module_util_a_QML) $(libqml_module_util_a_Singleton_QML)
QML_MODULE_util_NODIST_EXTRA = util/qmlcache_loader.cpp
QML_MODULE_widgets_SRC = $(libqml_module_widgets_a_QML) $(libqml_module_widgets_a_Singleton_QML)
QML_MODULE_widgets_NODIST_EXTRA = widgets/qmlcache_loader.cpp
endif


libqt_plugin_la_QML_MODULES = \
	dialogs \
	maininterface \
	medialibrary \
	menus \
	network \
	player \
	playercontrols \
	playlist \
	style \
	util \
	widgets

# qmlcachegen must be provided every other module within each module because of dependency:
QML_CACHEGEN_EXTRA_ARGS = -I $(builddir)/qmlimportdir

libqt_plugin_la_ALL_QML = \
	$(libqml_module_dialogs_a_QML) \
	$(libqml_module_maininterface_a_QML) \
	$(libqml_module_medialibrary_a_QML) \
	$(libqml_module_menus_a_QML) \
	$(libqml_module_network_a_QML) \
	$(libqml_module_player_a_QML) \
	$(libqml_module_player_a_Singleton_QML) \
	$(libqml_module_playercontrols_a_QML) \
	$(libqml_module_playlist_a_QML) \
	$(libqml_module_style_a_QML) \
	$(libqml_module_style_a_Singleton_QML) \
	$(libqml_module_util_a_QML) \
	$(libqml_module_util_a_Singleton_QML) \
	$(libqml_module_widgets_a_QML)

# Shaders:
libqt_plugin_la_SHADER_FRAG = shaders/FadingEdge.frag \
                              shaders/Noise.frag \
                              shaders/RectFilter.frag \
                              shaders/SDFAARoundedTexture.frag \
                              shaders/SDFAARoundedTexture_cropsupport_bordersupport.frag \
                              shaders/DitheredTexture.frag \
                              shaders/FastBlend.frag \
                              shaders/FastBlend_additive.frag \
                              shaders/FastBlend_multiply.frag \
                              shaders/FastBlend_screen.frag \
                              shaders/RoundedRectangleShadow.frag \
                              shaders/RoundedRectangleShadow_hollow.frag \
                              shaders/MusicScene.frag \
                              shaders/VoronoiSnow.frag \
                              shaders/DualKawaseBlur_upsample.frag \
                              shaders/DualKawaseBlur_downsample.frag \
                              shaders/DualKawaseBlur_upsample_postprocess.frag \
                              shaders/Arc.frag \
                              shaders/FadingEdgeMask.frag

libqt_plugin_la_SHADER_VERT = shaders/TexturedPoint2D.vert \
                              shaders/FadingEdgeX.vert \
                              shaders/FadingEdgeY.vert \
                              shaders/SubTexture.vert \
                              shaders/BackdropBlend.vert

libqt_plugin_la_SHADER = $(libqt_plugin_la_SHADER_FRAG) $(libqt_plugin_la_SHADER_VERT)

if ENABLE_QT

BUILT_SOURCES += \
    $(libqt_plugin_la_SHADER_FRAG:.frag=.frag.qsb) \
    $(libqt_plugin_la_SHADER_VERT:.vert=.vert.qsb)

QSB_PARAMS = --glsl="300 es,130,150" --batchable -O
if HAVE_WIN32
QSB_PARAMS += --hlsl=50 -c
endif
if HAVE_DARWIN
QSB_PARAMS += --msl=12
endif

QSB_EXTRA_PATH =
if HAVE_FXC
QSB_EXTRA_PATH += $(FXC_PATH):
endif

qsb_verbose = $(qsb_verbose_$(V))
qsb_verbose_ = $(qsb_verbose__$(AM_DEFAULT_VERBOSITY))
qsb_verbose_0 = @echo "  QSB     " $@;
qsb_verbose__0 = $(qsb_verbose_0)

QSB_PARAMS_VERBOSE = $(QSB_PARAMS_VERBOSE_$(V))
QSB_PARAMS_VERBOSE_ = $(QSB_PARAMS_VERBOSE__$(AM_DEFAULT_VERBOSITY))
QSB_PARAMS_VERBOSE_0 = -s
QSB_PARAMS_VERBOSE__0 = $(QSB_PARAMS_VERBOSE_0)

EXTRA_DIST += shaders/Common.glsl shaders/SDF.glsl

$(libqt_plugin_la_SHADER_FRAG:.frag=.frag.qsb) $(libqt_plugin_la_SHADER_VERT:.vert=.vert.qsb): shaders/Common.glsl shaders/SDF.glsl

$(libqt_plugin_la_SHADER_FRAG:.frag=.frag.qsb):
	$(qsb_verbose)PATH="$(QSB_EXTRA_PATH)$$PATH" $(QSB) $(QSB_PARAMS) $(QSB_PARAMS_VERBOSE) -o $@ $(srcdir)/$(@:.qsb=)

$(libqt_plugin_la_SHADER_VERT:.vert=.vert.qsb):
	$(qsb_verbose)PATH="$(QSB_EXTRA_PATH)$$PATH" $(QSB) $(QSB_PARAMS) $(QSB_PARAMS_VERBOSE) -o $@ $(srcdir)/$(@:.qsb=)

shaders/shaders.qrc: $(libqt_plugin_la_SHADER) Makefile
	$(AM_V_GEN)$(PYTHON3) $(srcdir)/scripts/genqrc.py -o $@ --prefix shaders --sources $(libqt_plugin_la_SHADER_FRAG:.frag=.frag.qsb) $(libqt_plugin_la_SHADER_VERT:.vert=.vert.qsb)

shaders/shaders.cpp: shaders/shaders.qrc $(libqt_plugin_la_SHADER_FRAG:.frag=.frag.qsb) $(libqt_plugin_la_SHADER_VERT:.vert=.vert.qsb)
	$(AM_V_GEN) $(RCC) $(RCC_EXTRA_PARAMS) --name shaders -o $@ $<

libqt_plugin_la_SOURCES += $(libqt_plugin_la_SHADER)
CLEANFILES += shaders/shaders.qrc

lib_qt_plugin_la_QRC = assets.qrc

if HAVE_WIN32
lib_qt_plugin_la_QRC += windows.qrc

windows.cpp: $(libqt_plugin_la_RES)
windows.cpp: windows.qrc
	$(AM_V_GEN)$(RCC) $(RCC_EXTRA_PARAMS) --name windows -o $@ $<

nodist_libqt_plugin_la_SOURCES += windows.cpp
endif

EXTRA_DIST += $(lib_qt_plugin_la_QRC) $(libqt_plugin_la_RES) $(libqt_plugin_la_SHADER)

nodist_libqt_plugin_la_SOURCES += assets.cpp  shaders/shaders.cpp
endif

# Emit shader source dependencies so that the built shaders are properly
# registered with the sources as prerequisites
shaders/shaders.deps: Makefile
	$(AM_V_at)$(MKDIR_P) $(@D)
	$(AM_V_at){ \
	  for s in $(libqt_plugin_la_SHADER_FRAG) $(libqt_plugin_la_SHADER_VERT); do \
	    echo "$$s.qsb: $(srcdir)/$$s"; \
	  done; \
	} > $@.tmp && mv $@.tmp $@

BUILT_SOURCES += shaders/shaders.deps
CLEANFILES    += shaders/shaders.deps

-include shaders/shaders.deps

if ENABLE_VLM
nodist_libqt_plugin_la_SOURCES += dialogs/vlm/vlm.moc.cpp
endif

# Dynamically generate the rules dependencies so that rebuilds are working
# properly. Since this is not GNU Make, we cannot generate the rules using
# text functions.
QML_RULES_DEPS = $(libqt_plugin_la_QML_MODULES:=/qml.deps)

QML_QMLTYPES_DEP =
if HAVE_QMLTYPEREGISTRAR
if HAVE_QMLCACHEGEN
QML_QMLTYPES_DEP += $(@D)/plugins.qmltypes
endif
endif

# Since every QML modules is built into a given directory, we can use $(@D)
# to get the module name.
# A regenerated Makefile can leave newer includes with the old file list.
# Compare the current list on each parse; cmp keeps unchanged includes stable.
.PHONY: force-qml-deps
force-qml-deps:

$(QML_RULES_DEPS): force-qml-deps
	$(AM_V_at)$(MKDIR_P) $(@D)
	$(AM_V_at){ \
	  echo '$(@D)/qmldir.qrc: $(@D)/qmldir'; \
	  echo '$(@D)/res.qrc $(@D)/qmldir: $(@D)/qml_modules.stamp $(QML_QMLTYPES_DEP)'; \
	  echo '$(@D)/metatypes.moc.json: $(@D)/metatypes.stamp'; \
	  echo '$(@D)/plugins.qmltypes: $(@D)/qmltypes.stamp'; \
	  echo '$(@D)/qmlcachegen.rsp: $$(builddir)/$(@D)/res.qrc'; \
	  echo '$(@D)/qmlcache_loader.cpp: $(@D)/qmlcachegen.rsp'; \
	  echo '$(@D)/qmlassets.cpp: $$(builddir)/$(@D)/qmldir.qrc $$(builddir)/$(@D)/res.qrc'; \
	  echo '$(@D)/qmlassets.cpp: $$(libqml_module_$(@D)_a_QML) $$(libqml_module_$(@D)_a_Singleton_QML)'; \
	  for s in $(libqml_module_$(@D)_a_QML) $(libqml_module_$(@D)_a_Singleton_QML); do \
	    echo "$${s%.*}.cpp: "'$$(builddir)/$(@D)/res.qrc'; \
	  done; \
	  qmldirs=; \
	  for s in $(libqt_plugin_la_QML_MODULES); do \
	    qmldirs="$$qmldirs \$$(builddir)/$$s/qmldir"; \
	  done; \
	  for s in $(libqml_module_$(@D)_a_QML) $(libqml_module_$(@D)_a_Singleton_QML); do \
	    echo "$${s%.*}.cpp:$$qmldirs"; \
	  done; \
	} > $@.tmp && \
	if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

BUILT_SOURCES += $(QML_RULES_DEPS)
CLEANFILES += $(QML_RULES_DEPS)

-include $(QML_RULES_DEPS)

# QRC/qmldir generation depends on the list of files (defined here) but
# not the file contents. Use per-module stamp files so that changes to
# one module's file list don't trigger rebuilds in other modules.
QML_MODULE_STAMPS =
if ENABLE_QT
QML_MODULE_STAMPS += $(libqt_plugin_la_QML_MODULES:=/qml_modules.stamp)
endif

# Pre-expand target lists into named variables so that automake does not
# see the same '$(libqt_plugin_la_QML_MODULES' prefix repeated across
# conditionals and emit spurious "was already defined" warnings.
QML_MODULE_RES_QRC = $(libqt_plugin_la_QML_MODULES:=/res.qrc)
QML_MODULE_QMLDIR = $(libqt_plugin_la_QML_MODULES:=/qmldir)
QML_MODULE_QMLDIR_QRC = $(libqt_plugin_la_QML_MODULES:=/qmldir.qrc)

$(QML_MODULE_STAMPS): Makefile
	$(AM_V_at)$(MKDIR_P) $(@D); \
	echo '$(libqml_module_$(@D)_a_Module) $(libqml_module_$(@D)_a_ModulePath) $(libqml_module_$(@D)_a_QML) $(libqml_module_$(@D)_a_Singleton_QML)' > $@.tmp; \
	if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

$(QML_MODULE_RES_QRC):
	$(AM_V_GEN)$(PYTHON3) $(srcdir)/scripts/genqrc.py \
	-o $@ \
	-s $(srcdir) \
	--prefix qt/qml/$(libqml_module_$(@D)_a_ModulePath) \
	--sources $(libqml_module_$(@D)_a_QML) $(libqml_module_$(@D)_a_Singleton_QML)

# We symlink the QML files to the qmldir directory, because our modules may depend on
# each other, and `qmlcachegen` should access them. In the future, when we eliminate
# cyclic dependency, instead of this we can provide the compiled files to each module.
$(QML_MODULE_QMLDIR):
	$(AM_V_at) for f in $(libqml_module_$(@D)_a_QML); do \
		$(LN_S) -f $(abs_srcdir)/$$f $(@D)/; \
	done
	$(AM_V_at) for f in $(libqml_module_$(@D)_a_Singleton_QML); do \
		$(LN_S) -f $(abs_srcdir)/$$f $(@D)/; \
	done
	$(AM_V_GEN)$(PYTHON3) $(srcdir)/scripts/genqmldir.py \
	-o $@ \
	--prefix qt/qml \
	--module $(libqml_module_$(@D)_a_Module) \
	--sources $(libqml_module_$(@D)_a_QML) \
	--singletons $(libqml_module_$(@D)_a_Singleton_QML) \
	--typeinfo=plugins.qmltypes
	$(AM_V_at) $(MKDIR_P) qmlimportdir/$(libqml_module_$(@D)_a_ModulePath)
	$(AM_V_at) $(LN_S) -f $(abs_builddir)/$@ qmlimportdir/$(libqml_module_$(@D)_a_ModulePath)
	$(AM_V_at) for f in $(libqml_module_$(@D)_a_QML); do \
		$(LN_S) -f $(abs_srcdir)/$$f qmlimportdir/$(libqml_module_$(@D)_a_ModulePath); \
	done
	$(AM_V_at) for f in $(libqml_module_$(@D)_a_Singleton_QML); do \
		$(LN_S) -f $(abs_srcdir)/$$f qmlimportdir/$(libqml_module_$(@D)_a_ModulePath); \
	done

# Akin to QML_RULES_DEPS:
QML_SYMLINK_FILE_DEPS = $(libqt_plugin_la_QML_MODULES:=/qmlsymlinkfiles.deps)
$(QML_SYMLINK_FILE_DEPS): Makefile
	$(AM_V_at)$(MKDIR_P) $(@D)
	$(AM_V_at){ \
	  for f in $(libqml_module_$(@D)_a_ModulePath); do \
	    echo "CLEANFILES += qmlimportdir/$$f/qmldir qmlimportdir/$$f/plugins.qmltypes"; \
	  done; \
	  for f in $(libqml_module_$(@D)_a_QML) $(libqml_module_$(@D)_a_Singleton_QML); do \
	    echo "CLEANFILES += $(@D)/$$(basename $$f)"; \
	    echo "CLEANFILES += qmlimportdir/$(libqml_module_$(@D)_a_ModulePath)/$$(basename $$f)"; \
	  done; \
	} > $@.tmp && mv $@.tmp $@

BUILT_SOURCES += $(QML_SYMLINK_FILE_DEPS)

-include $(QML_SYMLINK_FILE_DEPS)

# qmldir must remain because `qmlcachegen` needs it:
.PRECIOUS: $(libqt_plugin_la_QML_MODULES:=/qmldir)

# The metatypes and qmltypes files are only rewritten when their content
# changes, so that a change in one module does not trigger a rebuild of
# every other modules
QT_METATYPES = $(libqt_plugin_la_QML_MODULES:=/metatypes.moc.json)
QT_METATYPES_STAMPS = $(libqt_plugin_la_QML_MODULES:=/metatypes.stamp)
$(QT_METATYPES_STAMPS): $(nodist_libqt_plugin_la_SOURCES)
	$(AM_V_GEN)files=; \
	for f in $(nodist_libqt_plugin_la_SOURCES); do \
	    case "$$f" in \
	        $(@D)/*.moc.cpp) files="$$files $$f.json" ;; \
	    esac; \
	done; \
	if [ -n "$$files" ]; then \
	    $(MOC) --collect-json -o $(@D)/metatypes.moc.json.tmp $$files; \
	else \
	    echo '[]' > $(@D)/metatypes.moc.json.tmp; \
	fi && \
	if cmp -s $(@D)/metatypes.moc.json.tmp $(@D)/metatypes.moc.json; then \
	    rm -f $(@D)/metatypes.moc.json.tmp; \
	else \
	    mv -f $(@D)/metatypes.moc.json.tmp $(@D)/metatypes.moc.json; \
	fi
	$(AM_V_at)touch $@

$(QT_METATYPES):
	@test -f $@ || rm -f $(@D)/metatypes.stamp
	@test -f $@ || $(MAKE) $(AM_MAKEFLAGS) $(@D)/metatypes.stamp

CLEANFILES += $(QT_METATYPES_STAMPS)

# FIXME: It does not seem qmake is able to query the path for metatypes
QT_METATYPES_DIR = $(QT_ARCHDATA_DIRECTORY)/metatypes

if HAVE_QMLTYPEREGISTRAR
if HAVE_QMLCACHEGEN

qmltyperegistrar_verbose = $(qmltyperegistrar_verbose_$(V))
qmltyperegistrar_verbose_ = $(qmltyperegistrar_verbose__$(AM_DEFAULT_VERBOSITY))
qmltyperegistrar_verbose_0 = @echo "  TYPEREG " $@;
qmltyperegistrar_verbose__0 = $(qmltyperegistrar_verbose_0)

QMLTYPEREGISTRAR_EXTRA_ARGS = --follow-foreign-versioning

# We provide the built-in Qt metatypes, and other modules of VLC.
# Note that we currently do not make use of `qmltyperegistrations.cpp`

QML_TYPES = $(libqt_plugin_la_QML_MODULES:=/plugins.qmltypes)
QML_TYPES_STAMPS = $(libqt_plugin_la_QML_MODULES:=/qmltypes.stamp)

# qmltyperegistrar always rewrites its output,
# so generate into a temporary file and only replace plugins.qmltypes
# when its content changes.
$(QML_TYPES_STAMPS): $(QT_METATYPES)
	$(qmltyperegistrar_verbose) \
	found=; \
	for f in $(QT_METATYPES_DIR)/*.json; do \
	    [ -f "$$f" ] && found=1 && break; \
	done; \
	if [ -z "$$found" ]; then \
	    echo "error: no Qt metatypes (*.json) found in '$(QT_METATYPES_DIR)', check QT_METATYPES_DIR" >&2; \
	    exit 1; \
	fi; \
	foreign=; \
	for f in $^ $(QT_METATYPES_DIR)/*.json; do \
	    [ "$$f" = "$(@D)/metatypes.moc.json" ] && continue; \
	    [ -f "$$f" ] || continue; \
	    foreign="$${foreign:+$$foreign,}$$f"; \
	done; \
	$(QMLTYPEREGISTRAR) \
	    --import-name=$(libqml_module_$(@D)_a_Module) \
	    --major-version=1 --minor-version=0 \
	    --private-includes $(QMLTYPEREGISTRAR_EXTRA_ARGS) \
	    -o $(@D)/qmltyperegistrations.cpp \
	    --generate-qmltypes=$(@D)/plugins.qmltypes.tmp $(@D)/metatypes.moc.json \
	    --foreign-types="$$foreign" && \
	if cmp -s $(@D)/plugins.qmltypes.tmp $(@D)/plugins.qmltypes; then \
	    rm -f $(@D)/plugins.qmltypes.tmp; \
	else \
	    mv -f $(@D)/plugins.qmltypes.tmp $(@D)/plugins.qmltypes; \
	fi
	$(AM_V_at) $(MKDIR_P) qmlimportdir/$(libqml_module_$(@D)_a_ModulePath)
	$(AM_V_at) $(LN_S) -f $(abs_builddir)/$(@D)/plugins.qmltypes qmlimportdir/$(libqml_module_$(@D)_a_ModulePath)
	$(AM_V_at)touch $@

$(QML_TYPES):
	@test -f $@ || rm -f $(@D)/qmltypes.stamp
	@test -f $@ || $(MAKE) $(AM_MAKEFLAGS) $(@D)/qmltypes.stamp

CLEANFILES += $(QML_TYPES) $(QML_TYPES_STAMPS) $(libqt_plugin_la_QML_MODULES:=/qmltyperegistrations.cpp) $(libqt_plugin_la_QML_MODULES:=/metatypes.moc.json)

if ENABLE_QT
BUILT_SOURCES += $(QML_TYPES)
endif

endif # HAVE_QMLCACHEGEN
endif # HAVE_QMLTYPEREGISTRAR

$(QML_MODULE_QMLDIR_QRC):
	$(AM_V_GEN)$(PYTHON3) $(srcdir)/scripts/genqrc.py -o $@ \
	--prefix qt/qml/$(libqml_module_$(@D)_a_ModulePath) --sources $<

CLEANFILES += $(QML_MODULE_STAMPS) $(QML_MODULE_RES_QRC) $(QML_MODULE_QMLDIR) $(QML_MODULE_QMLDIR_QRC) $(libqml_module_util_a_QML:.qml=.cpp)

if HAVE_QMLCACHEGEN

libqt_plugin_la_CPPFLAGS += -DQT_USE_QMLCACHEGEN

cachegen_verbose = $(cachegen_verbose_$(V))
cachegen_verbose_ = $(cachegen_verbose__$(AM_DEFAULT_VERBOSITY))
cachegen_verbose_0 = @echo " CACHEGEN " $@;
cachegen_verbose__0 = $(cachegen_verbose_0)

# We need to use --bare because we need to support cross compilation:
QML_CACHEGEN_EXTRA_ARGS += --bare -I $(QT_QML_DIRECTORY)

QML_CACHEGEN_EXTRA_ARGS += --validate-basic-blocks

# Each .qml/.js/.mjs is compiled with its module's res.qrc as prerequisite. The
# per-module qrc isn't derivable from the target path, so pick it out of $^.
qml_resource = for f in $^; do case $$f in *.qrc) echo --resource=$$f;; esac; done

.qml.cpp:
	$(cachegen_verbose)$(QMLCACHEGEN) $(QML_CACHEGEN_EXTRA_ARGS) `$(qml_resource)` -o $@ $<

.js.cpp:
	$(cachegen_verbose)$(QMLCACHEGEN) $(QML_CACHEGEN_EXTRA_ARGS) `$(qml_resource)` -o $@ $<

.mjs.cpp:
	$(cachegen_verbose)$(QMLCACHEGEN) $(QML_CACHEGEN_EXTRA_ARGS) `$(qml_resource)` -o $@ $<

# Pre-expand target lists into named variables so that automake does not
# see the same $(libqt_plugin_la_QML_MODULES prefix repeated across
# conditionals and emit spurious "was already defined" warnings.
QML_MODULE_CACHEGEN_RSP = $(libqt_plugin_la_QML_MODULES:=/qmlcachegen.rsp)
QML_MODULE_CACHELOADER = $(libqt_plugin_la_QML_MODULES:=/qmlcache_loader.cpp)
QML_MODULE_CACHEGEN_ASSETS = $(libqt_plugin_la_QML_MODULES:=/qmlassets.cpp)

$(QML_MODULE_CACHEGEN_RSP):
	$(AM_V_GEN)$(PYTHON3) $(srcdir)/scripts/qrc2rsp.py --output $@ $^

$(QML_MODULE_CACHELOADER):
	$(cachegen_verbose)$(QMLCACHEGEN) $(QML_CACHEGEN_EXTRA_ARGS) --resource-name $(@D)_cachegen --resource=$(builddir)/$(@D)/res.qrc -o $@ @$<

# Keep the sources beside the compiled units. Qt must be able to fall back
# when cached units are disabled or rejected by the runtime.
$(QML_MODULE_CACHEGEN_ASSETS): Makefile
	$(AM_V_GEN)$(RCC) $(RCC_EXTRA_PARAMS) --name $(@D)_assets \
	-o $@ $(builddir)/$(@D)/qmldir.qrc $(builddir)/$(@D)/res.qrc


CLEANFILES += \
	$(QML_MODULE_CACHELOADER) \
	$(QML_MODULE_CACHEGEN_RSP) \
	$(QML_MODULE_CACHEGEN_ASSETS) \
	$(libqt_plugin_la_ALL_QML:.qml=.cpp)

else

#package all qml from the genreated QRC files

# See comment above QML_MODULE_RES_QRC for why this is a named variable.
QML_MODULE_ASSETS = $(libqt_plugin_la_QML_MODULES:=/qmlassets.cpp)

$(QML_MODULE_ASSETS):
	$(AM_V_GEN)$(RCC) $(RCC_EXTRA_PARAMS) --name $(@D)_assets \
	-o $@ $(builddir)/$(@D)/qmldir.qrc $(builddir)/$(@D)/res.qrc

nodist_libqt_plugin_la_SOURCES += $(QML_MODULE_ASSETS)
if ENABLE_QT
BUILT_SOURCES += $(QML_MODULE_RES_QRC) $(QML_MODULE_QMLDIR)
endif

endif

EXTRA_DIST += $(libqt_plugin_la_QML)

assets.cpp: $(libqt_plugin_la_RES)
assets.cpp: assets.qrc
	$(AM_V_GEN)$(RCC) $(RCC_EXTRA_PARAMS) --name assets -o $@ $<


if HAVE_QT_GTK
libqt_gtktheme_plugin_la_CXXFLAGS = $(AM_CXXFLAGS) $(GTK3_CFLAGS) $(QT_CFLAGS)
libqt_gtktheme_CPPFLAGS = $(AM_CPPFLAGS)
libqt_gtktheme_plugin_la_LIBADD = $(GTK3_LIBS) $(QT_LIBS)
libqt_gtktheme_plugin_la_LDFLAGS = $(AM_LDFLAGS) $(QT_LDFLAGS)
libqt_gtktheme_plugin_la_SOURCES = \
	style/gtkthemeprovider/gtk_compat.cpp \
	style/gtkthemeprovider/gtk_compat.h \
	style/gtkthemeprovider/gtkthemeprovider.cpp \
	style/gtkthemeprovider/gtk_util.cpp \
	style/gtkthemeprovider/gtk_util.h \
	style/gtkthemeprovider/nav_button_provider_gtk.cpp \
	style/gtkthemeprovider/nav_button_provider_gtk.h \
	style/gtkthemeprovider/scoped_gobject.h
if ENABLE_QT
gui_PLUGINS += libqt_gtktheme_plugin.la
endif
endif

if ENABLE_QT
gui_PLUGINS += libqt_plugin.la
BUILT_SOURCES += $(nodist_libqt_plugin_la_SOURCES)
if !HAVE_WIN32
if !HAVE_OS2
if !HAVE_IOS_OR_TVOS
if !HAVE_XROS
pkglibexec_PROGRAMS = vlc-qt-check
VLC_QT_CHECK_DEP = $(builddir)/../../vlc-qt-check

$(builddir)/../../vlc-qt-check: vlc-qt-check
	$(AM_V_GEN)cd ../../ && $(LN_S) -f gui/qt/vlc-qt-check . && chmod +x vlc-qt-check
endif
endif
endif
endif
endif

if ENABLE_QT
# An earlier install bundled these; drop them so packaging does not copy them.
install-data-hook:
	for name in musicbrainz lastfm french-tv google-images radio-browser; do \
		rm -rf "$(DESTDIR)$(datadir)/vlc/addons/reference/$$name"; \
	done
endif

# The bundled add-on sources, and the SDK crate that they use.
dist-hook:
	tar -C "$(top_srcdir)" -cf - --exclude=target --exclude=dist --exclude=__pycache__ \
		$(addprefix contrib-addons/,README.md sdk/message-v1 $(addon_bundled_names)) | tar -C "$(top_distdir)" -xf -
EXTRA_DIST += util/artwork_approval.hpp player/lyric_timeline.hpp util/warning_log_buffer.hpp
