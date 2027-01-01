#include "Demucs.h"
#include "model.hpp"

struct demucs::Model { demucscpp::demucs_model model; };

void demucs::Deleter::operator() (Model* m) const { delete m; }

demucs::ModelPtr demucs::load (const std::string& file)
{
    try
    {
        ModelPtr m (new Model());
        if (demucscpp::load_demucs_model (file, &m->model) && ! m->model.is_4sources)
            return m;
    }
    catch (...) {}
    return nullptr;
}

void demucs::separate (const Model& m, const float* left, const float* right, int n, float* const* out, const std::function<void (float)>& progress)
{
    Eigen::MatrixXf audio (2, n);
    audio.row (0) = Eigen::Map<const Eigen::RowVectorXf> (left, n);
    audio.row (1) = Eigen::Map<const Eigen::RowVectorXf> (right, n);
    const auto stems = demucscpp::demucs_inference (m.model, audio, [&] (float p, const std::string&) { progress (p); });
    for (int s = 0; s < 6; ++s)
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
                out[2 * s + c][i] = stems (s, c, i);
}
