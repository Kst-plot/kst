

kst_init_plugin(src/plugins "")


message(STATUS "Building dataobject plugins-------------------")
kst_add_plugin(dataobject bin)
kst_add_plugin(dataobject chop)
kst_add_plugin(dataobject linefit)
kst_add_plugin(dataobject lockin)
kst_add_plugin(dataobject phase)
kst_add_plugin(dataobject shift)
kst_add_plugin(dataobject statistics)
kst_add_plugin(dataobject syncbin)
kst_add_plugin(dataobject crossspectrum)
kst_add_plugin(dataobject effectivebandwidth)
kst_add_plugin(dataobject genericfilter)
kst_add_plugin(dataobject activitylevel)

kst_add_plugin(filters cumulativesum)
kst_add_plugin(filters cumulativeaverage)
kst_add_plugin(filters hpboxcar)
kst_add_plugin(filters boxcar)
kst_add_plugin(filters movingaverage)
kst_add_plugin(filters movingmedian)
kst_add_plugin(filters despike)
kst_add_plugin(filters flag)
kst_add_plugin(filters unwind)
kst_add_plugin(filters window)
kst_add_plugin(filters differentiation)
kst_add_plugin(filters exponential)

if(TARGET GSL::gsl)
	include_directories(${GSL_INCLUDE_DIR})
	macro(kst_add_gsl_plugin dir name)
		kst_add_plugin(${dir} ${name} LINK_LIBRARIES GSL::gsl)
	endmacro()
	
	kst_add_gsl_plugin(dataobject/convolution    convolve)
	kst_add_gsl_plugin(dataobject/convolution    deconvolve)
	kst_add_gsl_plugin(dataobject/correlation    autocorrelation)
	kst_add_gsl_plugin(dataobject/correlation    crosscorrelation)
	kst_add_gsl_plugin(dataobject/interpolations akima)
	kst_add_gsl_plugin(dataobject/interpolations akimaperiodic)
	kst_add_gsl_plugin(dataobject/interpolations cspline)
	kst_add_gsl_plugin(dataobject/interpolations csplineperiodic)
	kst_add_gsl_plugin(dataobject/interpolations linear)
	kst_add_gsl_plugin(dataobject/interpolations polynomial)
	kst_add_gsl_plugin(dataobject                noiseaddition)
	kst_add_gsl_plugin(dataobject                periodogram)

	kst_add_gsl_plugin(filters butterworth_bandpass)
	kst_add_gsl_plugin(filters butterworth_bandstop)
	kst_add_gsl_plugin(filters butterworth_highpass)
	kst_add_gsl_plugin(filters butterworth_lowpass)
	
	kst_add_gsl_plugin(fits exponential_unweighted)
	kst_add_gsl_plugin(fits exponential_weighted)
	kst_add_gsl_plugin(fits gaussian_unweighted)
	kst_add_gsl_plugin(fits gaussian_weighted)
	kst_add_gsl_plugin(fits gradient_unweighted)
	kst_add_gsl_plugin(fits gradient_weighted)
	kst_add_gsl_plugin(fits kneefrequency)
	kst_add_gsl_plugin(fits linear_unweighted)
	kst_add_gsl_plugin(fits linear_weighted)
	kst_add_gsl_plugin(fits lorentzian_unweighted)
	kst_add_gsl_plugin(fits lorentzian_weighted)
	kst_add_gsl_plugin(fits polynomial_unweighted)
	kst_add_gsl_plugin(fits polynomial_weighted)
	kst_add_gsl_plugin(fits sinusoid_unweighted)
	kst_add_gsl_plugin(fits sinusoid_weighted)
endif()






# Template for new data-object plugins: built so it keeps compiling, but not installed
kst_add_plugin(. sampleplugin NO_INSTALL)
