include_directories(SYSTEM ${GTEST_INCLUDE_DIRS})
include_directories(SYSTEM ${GMOCK_INCLUDE_DIRS})

file(GLOB UNITTEST_SRC_FILES
    main.cpp

    esm/testfixedstring.cpp
    esm/testrefid.cpp
    esm/variant.cpp

    lua/testasync.cpp
    lua/testconfiguration.cpp
    lua/testinputactions.cpp
    lua/testinputregistry.cpp
    lua/testl10n.cpp
    lua/testlua.cpp
    lua/testscriptscontainer.cpp
    lua/testscriptscontainermore.cpp
    lua/testserialization.cpp
    lua/teststorage.cpp
    lua/teststoragesections.cpp
    lua/testuicontent.cpp
    lua/testutf8.cpp
    lua/testutilpackage.cpp
    lua/testutilpackagemore.cpp
    lua/testyaml.cpp

    misc/compression.cpp
    misc/progressreporter.cpp
    misc/testendianness.cpp
    misc/testthread.cpp
    misc/testmathutil.cpp
    misc/testresourcehelpers.cpp
    misc/testresourcepaths.cpp
    misc/teststringops.cpp

    nifloader/testbulletnifloader.cpp
    nifloader/testhavokcollision.cpp

    detournavigator/navigator.cpp
    detournavigator/settingsutils.cpp
    detournavigator/recastmeshbuilder.cpp
    detournavigator/gettilespositions.cpp
    detournavigator/makesettings.cpp
    detournavigator/recastmeshobject.cpp
    detournavigator/navmeshtilescache.cpp
    detournavigator/tilecachedrecastmeshmanager.cpp
    detournavigator/navmeshdb.cpp
    detournavigator/serialization.cpp
    detournavigator/asyncnavmeshupdater.cpp
    detournavigator/testdebug.cpp

    crashcatcher/testcrashframe.cpp

    debug/testheadlessrun.cpp
    debug/testosgnotifythreads.cpp

    serialization/binaryreader.cpp
    serialization/binarywriter.cpp
    serialization/sizeaccumulator.cpp
    serialization/integration.cpp

    settings/parser.cpp
    settings/shadermanager.cpp
    settings/testmanager.cpp
    settings/testvalues.cpp

    sdlutil/testdesktopconventions.cpp
    sdlutil/testgraphicscontext.cpp

    shader/glsles.cpp
    shader/parsedefines.cpp
    shader/parsefors.cpp
    shader/parselinks.cpp
    shader/shadermanager.cpp
    shader/shadermanagerglsles.cpp

    sqlite3/db.cpp
    sqlite3/request.cpp
    sqlite3/statement.cpp
    sqlite3/transaction.cpp

    esmloader/load.cpp
    esmloader/esmdata.cpp
    esmloader/record.cpp

    fallback/testfallback.cpp
    files/conversiontests.cpp
    files/testconfigurationmanager.cpp
    files/testgameini.cpp
    files/testfalloutinstall.cpp
    files/hash.cpp

    toutf8/toutf8.cpp

    esm4/includes.cpp
    esm4/testactorvalueinfo.cpp
    esm4/testaddonnode.cpp
    esm4/testammo.cpp
    esm4/testammoeffect.cpp
    esm4/testarmoraddon.cpp
    esm4/testbook.cpp
    esm4/testcamerapath.cpp
    esm4/testcamerashot.cpp
    esm4/testcaravancard.cpp
    esm4/testcaravandeck.cpp
    esm4/testcaravanmoney.cpp
    esm4/testcasino.cpp
    esm4/testcellwater.cpp
    esm4/testcensus.cpp
    esm4/testchallenge.cpp
    esm4/testclass.cpp
    esm4/testclimate.cpp
    esm4/testcombatdata.cpp
    esm4/testcombatstyle.cpp
    esm4/testconditionparams.cpp
    esm4/testcreature.cpp
    esm4/testcreaturecensus.cpp
    esm4/testcreaturemodel.cpp
    esm4/testdebris.cpp
    esm4/testdefaultobject.cpp
    esm4/testdehydrationstage.cpp
    esm4/testdialogue.cpp
    esm4/testeffectshader.cpp
    esm4/testenchantment.cpp
    esm4/testencounterzone.cpp
    esm4/testequipmentcensus.cpp
    esm4/testexplosion.cpp
    esm4/testfacegen.cpp
    esm4/testfaction.cpp
    esm4/testformidlist.cpp
    esm4/testactorrecords.cpp
    esm4/testitemrecords.cpp
    esm4/testland.cpp
    esm4/testplacedrecords.cpp
    esm4/testlinkedreference.cpp
    esm4/testlock.cpp
    esm4/testhungerstage.cpp
    esm4/testimagespace.cpp
    esm4/testidlemusic.cpp
    esm4/testmusicrecords.cpp
    esm4/testimagespacemodifier.cpp
    esm4/testimpactdata.cpp
    esm4/testimpactdataset.cpp
    esm4/testlevelled.cpp
    esm4/testlightingtemplate.cpp
    esm4/testloadorder.cpp
    esm4/testloadscreen.cpp
    esm4/testloadscreentype.cpp
    esm4/testmagiceffect.cpp
    esm4/testmapmarker.cpp
    esm4/testmediaset.cpp
    esm4/testmenuicon.cpp
    esm4/testmessage.cpp
    esm4/testmodeldata.cpp
    esm4/testnavigation.cpp
    esm4/testnavmesh.cpp
    esm4/testnote.cpp
    esm4/testnpc.cpp
    esm4/testoptionalsubrecords.cpp
    esm4/testpackage.cpp
    esm4/testpackagecensus.cpp
    esm4/testpackageschedule.cpp
    esm4/testperk.cpp
    esm4/testpluginorder.cpp
    esm4/testpokerchip.cpp
    esm4/testprimitive.cpp
    esm4/testprojectile.cpp
    esm4/testradiationstage.cpp
    esm4/testragdoll.cpp
    esm4/testrace.cpp
    esm4/testreader.cpp
    esm4/testreadergame.cpp
    esm4/testrecipe.cpp
    esm4/testrecipecategory.cpp
    esm4/testrecordreader.cpp
    esm4/testreferencecensus.cpp
    esm4/testregion.cpp
    esm4/testrepairlist.cpp
    esm4/testreputation.cpp
    esm4/testscript.cpp
    esm4/testscriptargs.cpp
    esm4/testscriptcode.cpp
    esm4/testscriptcodecensus.cpp
    esm4/testscriptcodecensusmore.cpp
    esm4/testsleepdeprivationstage.cpp
    esm4/testspell.cpp
    esm4/testsurvey.cpp
    esm4/testtalkingactivator.cpp
    esm4/testterminal.cpp
    esm4/testtree.cpp
    esm4/testvoicetype.cpp
    esm4/testwater.cpp
    esm4/testweapongamedata.cpp
    esm4/testweather.cpp
    esm4/testwornarmor.cpp
    esm4/testwornarmorcensus.cpp

    falloutmenu/testfont.cpp
    falloutmenu/testmenu.cpp
    falloutmenu/testopenmenu.cpp
    falloutmenu/testrichtext.cpp
    falloutmenu/testxml.cpp

    falloutscript/testactors.cpp
    falloutscript/testactortraits.cpp
    falloutscript/testactorvalues.cpp
    falloutscript/testanimationcommands.cpp
    falloutscript/testbarter.cpp
    falloutscript/testitemmods.cpp
    falloutscript/testrepair.cpp
    falloutscript/testwear.cpp
    falloutscript/testchargen.cpp
    falloutscript/testcombatcommands.cpp
    falloutscript/testcombatstate.cpp
    falloutscript/testcrafting.cpp
    falloutscript/testcrime.cpp
    falloutscript/teststanding.cpp
    falloutscript/testdamage.cpp
    falloutscript/testdestruction.cpp
    falloutscript/testdismember.cpp
    falloutscript/testdetection.cpp
    falloutscript/testhacking.cpp
    falloutscript/testblackjack.cpp
    falloutscript/testcaravan.cpp
    falloutscript/testcasino.cpp
    falloutscript/testchallenges.cpp
    falloutscript/testslots.cpp
    falloutscript/testsounddata.cpp
    falloutscript/testhotkeys.cpp
    falloutscript/testinteraction.cpp
    falloutscript/testderivedstats.cpp
    falloutscript/testfalldamage.cpp
    falloutscript/testmovement.cpp
    falloutscript/testprocesslevels.cpp
    falloutscript/testfootsteps.cpp
    falloutscript/testambient.cpp
    falloutscript/testnearwater.cpp
    falloutscript/testradio.cpp
    falloutscript/testmusic.cpp
    falloutscript/testhardcore.cpp
    falloutscript/testrestrictions.cpp
    falloutscript/testhitreactions.cpp
    falloutscript/testequipment.cpp
    falloutscript/testfightai.cpp
    falloutscript/testcharacterbody.cpp
    falloutscript/testragdollrules.cpp
    falloutscript/testgrabrules.cpp
    falloutscript/testnavmeshsearch.cpp
    falloutscript/testnavmeshdoors.cpp
    falloutscript/testnavmeshroute.cpp
    falloutscript/testnavmeshsmoother.cpp
    falloutscript/testnavmeshpather.cpp
    falloutscript/testpathfollower.cpp
    falloutscript/testplacedwater.cpp
    falloutscript/testformlists.cpp
    falloutscript/testlevelledlists.cpp
    falloutscript/testspawncommands.cpp
    falloutscript/testspawnrules.cpp
    falloutscript/testitemuse.cpp
    falloutscript/testlevelling.cpp
    falloutscript/testlockpick.cpp
    falloutscript/testspecialscreen.cpp
    falloutscript/testfacecontrolfile.cpp
    falloutscript/testfacelook.cpp
    falloutscript/testlimbs.cpp
    falloutscript/testpipboy.cpp
    falloutscript/testperks.cpp
    falloutscript/testfurniture.cpp
    falloutscript/testplacement.cpp
    falloutscript/testplayerprogress.cpp
    falloutscript/testmagic.cpp
    falloutscript/testhud.cpp
    falloutscript/testloadingmenu.cpp
    falloutscript/testloadscreens.cpp
    falloutscript/testregionline.cpp
    falloutscript/testmapmarkers.cpp
    falloutscript/testaimemory.cpp
    falloutscript/testactorstatus.cpp
    falloutscript/testobjectstate.cpp
    falloutscript/testpresentation.cpp
    falloutscript/testqueries.cpp
    falloutscript/testreferencestate.cpp
    falloutscript/testsettingtext.cpp
    falloutscript/testexesettings.cpp
    falloutscript/testswitches.cpp
    falloutscript/testreputation.cpp
    falloutscript/testsavecharacters.cpp
    falloutscript/testsaveworld.cpp
    falloutscript/testsavestate.cpp
    falloutscript/testvats.cpp
    falloutscript/testvatsvalue.cpp
    falloutscript/testplacedexplosives.cpp
    falloutscript/testchangesmap.cpp
    falloutscript/testcommandtable.cpp
    falloutscript/testconditions.cpp
    falloutscript/testdialoguerules.cpp
    falloutscript/testenableparents.cpp
    falloutscript/testmessagecommands.cpp
    falloutscript/testinterpreter.cpp
    falloutscript/testobjects.cpp
    falloutscript/testpackagecommands.cpp
    falloutscript/testplayercontrols.cpp
    falloutscript/testtriggervolumes.cpp
    falloutscript/testquests.cpp
    falloutscript/testscript.cpp
    falloutscript/testvanillacommands.cpp
    falloutscript/testmessagetext.cpp
    falloutscript/testvoicefiles.cpp
    falloutscript/testworldcommands.cpp
    falloutscript/testworldmath.cpp
    falloutscript/testworldrules.cpp
    fx/lexer.cpp
    fx/technique.cpp

    esm3/readerscache.cpp
    esm3/saveloadharness.hpp
    esm3/testsaveload.cpp
    esm3/testsavegamerecords.cpp
    esm3/testsaveobjects.cpp
    esm3/testcontentrecords.cpp
    esm3/testcreaturenpc.cpp
    esm3/testcells.cpp
    esm3/testdialogue.cpp
    esm3/testmagicfactionscriptplayer.cpp
    esm3/testoldplayer.cpp
    esm3/testmorrowindrecords.cpp
    esm3/testsavegamegaps.cpp
    esm3/testreaderandland.cpp
    esm3/testmappings.cpp
    esm3/testesmwriter.cpp
    esm3/testinfoorder.cpp
    esm3/testcstringids.cpp
    esm3/testmissingcontent.cpp

    myguiplatform/testmyguitexture.cpp

    nifosg/testkeyframes.cpp
    nifosg/testnifloader.cpp

    esmterrain/teststorage.cpp
    esmterrain/testgridsampling.cpp
    esmterrain/testtexturepath.cpp

    resource/testmeshoptimization.cpp
    resource/testmultiobjectcache.cpp
    resource/testobjectcache.cpp
    resource/testresourcesystem.cpp
    resource/testspeedtree.cpp

    terrain/testlodblock.cpp
    terrain/testlodindex.cpp

    vfs/testarchiveinvalidation.cpp
    vfs/testarchiveorder.cpp
    vfs/testpathutil.cpp

    sceneutil/color.cpp
    sceneutil/osgacontroller.cpp
    sceneutil/smoothnormals.cpp
    sceneutil/loddebug.cpp
    sceneutil/rgborder.cpp
    sceneutil/clipplane.cpp
    sceneutil/depthformat.cpp
    sceneutil/screencapture.cpp
    sceneutil/userdata.cpp
    sceneutil/nifbound.cpp

    bgsm/testfile.cpp
    bsa/testbsafile.cpp
    bsa/testcompressedbsafile.cpp
    bsa/testcompressedbsafilearchive.cpp

    nif/node.hpp
    nif/geometry.hpp
    nif/niftestfile.hpp
    nif/testanimsurvey.cpp
    nif/testbspline.cpp
    nif/testextradata.cpp
    nif/testhavok.cpp
    nif/testcontroller.cpp
    nif/testdata.cpp
    nif/testnode.cpp
    nif/testphysics.cpp
    nif/testparticle.cpp
    nif/testproperty.cpp
)

source_group(apps\\components-tests FILES ${UNITTEST_SRC_FILES})

openfallout_add_executable(components-tests ${UNITTEST_SRC_FILES})

target_link_libraries(components-tests
    GTest::GTest
    GMock::GMock
    components
)

if (USE_QT)
    target_sources(components-tests PRIVATE config/testlaunchersettings.cpp)
    target_link_libraries(components-tests components_qt)
endif()

if (BUILD_WITH_CODE_COVERAGE)
    openfallout_enable_coverage(components-tests)
endif()

file(DOWNLOAD
    https://gitlab.com/OpenMW/example-suite/-/raw/8966dab24692555eec720c854fb0f73d108070cd/data/template.omwgame
    ${CMAKE_CURRENT_BINARY_DIR}/data/template.omwgame
    EXPECTED_HASH SHA512=6e38642bcf013c5f496a9cb0bf3ec7c9553b6e86b836e7844824c5a05f556c9391167214469b6318401684b702d7569896bf743c85aee4198612b3315ba778d6
)

target_compile_definitions(components-tests
    PRIVATE OPENFALLOUT_DATA_DIR=u8"${CMAKE_CURRENT_BINARY_DIR}/data"
            OPENFALLOUT_PROJECT_SOURCE_DIR=u8"${PROJECT_SOURCE_DIR}")
