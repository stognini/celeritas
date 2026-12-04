//------------------------------- -*- C++ -*- -------------------------------//
// Copyright Celeritas contributors: see top-level COPYRIGHT file for details
// SPDX-License-Identifier: (Apache-2.0 OR MIT)
//---------------------------------------------------------------------------//
//! \file larceler/GeoSimExporter.cc
//---------------------------------------------------------------------------//
#include "GeoSimExporter.hh"

#include <TFile.h>
#include <art/Framework/Core/FileBlock.h>
#include <art/Framework/Principal/Event.h>
#include <art/Framework/Principal/Handle.h>
#include <art/Framework/Principal/Run.h>
#include <art/Framework/Principal/SubRun.h>
#include <art_root_io/TFileService.h>
#include <canvas/Utilities/InputTag.h>
#include <fhiclcpp/ParameterSet.h>
#include <larcore/CoreUtils/ServiceUtil.h>
#include <larcore/Geometry/Geometry.h>
#include <larcorealg/Geometry/OpDetGeo.h>
#include <lardataobj/Simulation/SimEnergyDeposit.h>
#include <messagefacility/MessageLogger/MessageLogger.h>
#include <nlohmann/json.hpp>

#include "corecel/Assert.hh"
#include "corecel/cont/Range.hh"

namespace celeritas
{
//---------------------------------------------------------------------------//
/*!
 * Construct with GDML geometry and export its information.
 */
GeoSimExporter::GeoSimExporter(Parameters const& config)
    : art::EDAnalyzer{config}
    , sim_tag_{config().SimulationLabel()}
    , export_opdet_ids_{config().ExportOpDetIds()}
    , export_json_{config().ExportJson()}
    , max_edeps_(config().MaxEdepsPerEvent())
{
    if (export_opdet_ids_)
    {
        this->write_opdet_tree();
    }
}

//---------------------------------------------------------------------------//
/*!
 * Create TTree with sim data.
 */
void GeoSimExporter::beginJob()
{
    // TTree and ROOT file writing is done automatically by the TFileService
    art::ServiceHandle<art::TFileService const> tfs;
    sim_tree_ = tfs->make<TTree>("sim_energy_deposits", "sim_energy_deposits");

#define GSE_CREATE_SIM_BRANCH(MEMBER) \
    sim_tree_->Branch(#MEMBER, &sim_edep_data_.MEMBER);

    // Branch names mimic sim::SimEnergyDeposit class getters
    GSE_CREATE_SIM_BRANCH(NumPhotons);
    GSE_CREATE_SIM_BRANCH(NumElectrons);
    GSE_CREATE_SIM_BRANCH(ScintYieldRatio);
    GSE_CREATE_SIM_BRANCH(Energy);
    GSE_CREATE_SIM_BRANCH(Time);
    GSE_CREATE_SIM_BRANCH(StartX);
    GSE_CREATE_SIM_BRANCH(StartY);
    GSE_CREATE_SIM_BRANCH(StartZ);
    GSE_CREATE_SIM_BRANCH(EndX);
    GSE_CREATE_SIM_BRANCH(EndY);
    GSE_CREATE_SIM_BRANCH(EndZ);
    GSE_CREATE_SIM_BRANCH(StartT);
    GSE_CREATE_SIM_BRANCH(EndT);
    GSE_CREATE_SIM_BRANCH(TrackID);
    GSE_CREATE_SIM_BRANCH(PdgCode);

#undef GSE_CREATE_SIM_BRANCH
}

//---------------------------------------------------------------------------//
/*!
 * Use art callback function to match the json output filename with the
 * \c TFileService.fileName definition.
 */
void GeoSimExporter::respondToOpenInputFile(art::FileBlock const& fb)
{
    if (!json_output_.is_open())
    {
        auto const input_file = fb.fileName();
        std::filesystem::path input_path{input_file};
        auto const json_filename = input_path.stem().string()
                                   + "-exporter.json";
        json_output_.open(json_filename, std::ios::out);
        if (!json_output_)
        {
            throw cet::exception("GeoSimExporter")
                << "Unable to open JSON output: " << json_filename;
        }
    }
}

//---------------------------------------------------------------------------//
/*!
 * Loop over optional larg4 Geant4 output simulation file event data with
 * \c IonAndScint objects and export test data.
 */
void GeoSimExporter::analyze(art::Event const& e)
{
    art::Handle<std::vector<sim::SimEnergyDeposit>> energy_deps;
    if (!e.getByLabel(sim_tag_, energy_deps))
    {
        mf::LogError("GeoSimExporterModule")
            << "Cannot find IonAndScint label. Either 1) missing input file "
               "(lar -c thisjob.fcl -s [geant4_output.root]) or 2) missing "
               "IonAndScint data in art::Event";
        return;
    }

    // Verify if data is present
    int const edeps_size = (*energy_deps).size();
    if (edeps_size == 0)
    {
        mf::LogWarning("GeoSimExporterModule")
            << "sim::SimEnergyDeposit data is valid but has zero entries; "
               "Skipping event";
        return;
    }

    // Clear all vectors before pushing back event data
    this->clear();

    // If the requested maximum number of energy deposits per event is <= 0,
    // store all. Otherwise, set the limit to be up to the size of the vector
    // to avoid a segfault
    int const num_edeps_stored = (max_edeps_ <= 0)           ? edeps_size
                                 : (max_edeps_ > edeps_size) ? edeps_size
                                                             : max_edeps_;

    nlohmann::json event;
    if (export_json_)
    {
        event["event_id"] = e.event();
        event["edeps"] = nlohmann::json::array();
    }

#define GSE_GET(MEMBER) sim_edep_data_.MEMBER->push_back(edep.MEMBER());

    for (int i = 0; i < num_edeps_stored; i++)
    {
        auto const& edep = (*energy_deps)[i];

        GSE_GET(NumPhotons);
        GSE_GET(NumElectrons);
        GSE_GET(ScintYieldRatio);
        GSE_GET(Energy);
        GSE_GET(Time);
        GSE_GET(StartX);
        GSE_GET(StartY);
        GSE_GET(StartZ);
        GSE_GET(EndX);
        GSE_GET(EndY);
        GSE_GET(EndZ);
        GSE_GET(StartT);
        GSE_GET(EndT);
        GSE_GET(TrackID);
        GSE_GET(PdgCode);

        if (export_json_)
        {
            auto json_edep = nlohmann::json{
                {"NumPhotons", edep.NumPhotons()},
                {"NumElectrons", edep.NumElectrons()},
                {"ScintYieldRatio", edep.ScintYieldRatio()},
                {"Energy", edep.Energy()},
                {"Time", edep.Time()},
                {"StartX", edep.StartX()},
                {"StartY", edep.StartY()},
                {"StartZ", edep.StartZ()},
                {"EndX", edep.EndX()},
                {"EndY", edep.EndY()},
                {"EndZ", edep.EndZ()},
                {"StartT", edep.StartT()},
                {"EndT", edep.EndT()},
                {"TrackID", edep.TrackID()},
                {"PdgCode", edep.PdgCode()},
            };
            event["edeps"].push_back(json_edep);
        }
    }

#undef GSDE_GET

    std::string log_msg = "Wrote " + std::to_string(num_edeps_stored)
                          + " SimEnergyDeposition object(s) to ROOT";

    sim_tree_->Fill();
    if (export_json_)
    {
        json_output_ << event.dump() << "\n";
        json_output_.flush();
        log_msg += " and JSON";
    }

    mf::LogInfo("GeoSimExporterModule") << log_msg;
}

//---------------------------------------------------------------------------//
/*!
 * Clear all \c sim::SimEnergyDeposit vector data before an event.
 */
void GeoSimExporter::clear()
{
#define GSE_CLEAR(MEMBER) sim_edep_data_.MEMBER->clear();

    GSE_CLEAR(NumPhotons);
    GSE_CLEAR(NumElectrons);
    GSE_CLEAR(ScintYieldRatio);
    GSE_CLEAR(Energy);
    GSE_CLEAR(Time);
    GSE_CLEAR(StartX);
    GSE_CLEAR(StartY);
    GSE_CLEAR(StartZ);
    GSE_CLEAR(EndX);
    GSE_CLEAR(EndY);
    GSE_CLEAR(EndZ);
    GSE_CLEAR(StartT);
    GSE_CLEAR(EndT);
    GSE_CLEAR(TrackID);
    GSE_CLEAR(PdgCode);

#undef GSE_CLEAR
}

//---------------------------------------------------------------------------//
/*!
 * Write optical detector ID and position information to a ROOT TTree.
 */
void GeoSimExporter::write_opdet_tree()
{
    // TTree and ROOT file writing is done automatically by the TFileService
    art::ServiceHandle<art::TFileService const> tfs;
    auto* det_info = tfs->make<TTree>("detector_info", "detector_info");

    auto const* geo = lar::providerFrom<geo::Geometry>();
    CELER_ASSERT(geo);  // art checks this already
    std::string name = geo->DetectorName();

    det_info->Branch("name", &name);
    det_info->Fill();

    auto* geo_data = tfs->make<TTree>("optical_detectors", "optical_detectors");
    std::array<double, 3> pos;
    std::string info;
    geo_data->Branch("pos", &pos);
    geo_data->Branch("info", &info);

    for (auto i : range(geo->NOpDets()))
    {
        auto const& opdet = geo->OpDetGeoFromOpDet(i);
        auto const& center = opdet.GetCenter();

        info = opdet.OpDetInfo(/* indent = */ "", /* verbosity = */ 1);
        pos = {center.x(), center.y(), center.z()};
        geo_data->Fill();
    }

    mf::LogInfo("GeoSimExporterModule")
        << "Saved detector information to root file";
}

//---------------------------------------------------------------------------//
}  // namespace celeritas
